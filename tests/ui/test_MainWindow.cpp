#include <algorithm>
#include <functional>
#include <initializer_list>
#include <memory>

#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QContextMenuEvent>
#include <QCursor>
#include <QDialog>
#include <QDir>
#include <QDropEvent>
#include <QFile>
#include <QFileInfo>
#include <QFontMetrics>
#include <QGuiApplication>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QKeyEvent>
#include <QLabel>
#include <QLayout>
#include <QLineEdit>
#include <QListView>
#include <QLocale>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QMimeData>
#include <QMouseEvent>
#include <QPointer>
#include <QPushButton>
#include <QRegularExpression>
#include <QScopeGuard>
#include <QScrollBar>
#include <QSet>
#include <QSignalSpy>
#include <QSlider>
#include <QSpinBox>
#include <QStackedWidget>
#include <QStatusBar>
#include <QTabWidget>
#include <QTemporaryDir>
#include <QTest>
#include <QThread>
#include <QTimeZone>
#include <QTimer>
#include <QToolBar>
#include <QToolButton>
#include <QTranslator>
#include <QTreeWidget>
#include <QUrl>
#include <QWheelEvent>

#include "../archive/ZipWriter.h"
#include "../core/RawNames.h"
#include "../image/TestImages.h"
#include "archive/ArchiveDataCache.h"
#include "core/AppPaths.h"
#include "core/AutoRotation.h"
#include "core/KeyAction.h"
#include "core/MemoryWatch.h"
#include "core/MouseInput.h"
#include "core/Settings.h"
#include "core/UiLanguage.h"
#include "diagnostics/CrashHandler.h"
#include "diagnostics/ErrorCenter.h"
#include "image/ImageLoader.h"
#include "image/ThumbnailService.h"
#include "library/ReadingHistory.h"
#include "ui/Appearance.h"
#include "ui/BookmarkBar.h"
#include "ui/BookmarkBubble.h"
#include "ui/BookmarkManagerDialog.h"
#include "ui/CategoryList.h"
#include "ui/DebugOverlay.h"
#include "ui/ElidedLabel.h"
#include "ui/ErrorListDialog.h"
#include "ui/FileActions.h"
#include "ui/FolderTreeModel.h"
#include "ui/FolderTreeView.h"
#include "ui/FrozenView.h"
#include "ui/Icons.h"
#include "ui/ImageInfoDialog.h"
#include "ui/LoadingIndicator.h"
#include "ui/MainWindow.h"
#include "ui/OverlayScrollBar.h"
#include "ui/PageSlider.h"
#include "ui/PageSliderPreview.h"
#include "ui/PreviewPanel.h"
#include "ui/ReadingHistoryDialog.h"
#include "ui/ReadingHistoryText.h"
#include "ui/ReadingPanel.h"
#include "ui/ResultsTag.h"
#include "ui/SearchBar.h"
#include "ui/SidePanel.h"
#include "ui/SizeText.h"
#include "ui/SystemOpen.h"
#include "ui/Theme.h"
#include "ui/ThumbnailModel.h"
#include "ui/ThumbnailPanel.h"
#include "ui/ToastStack.h"
#include "ui/TreeFindBar.h"
#include "ui/WelcomeView.h"
#include "utils/TaskScheduler.h"

#ifdef Q_OS_WIN
// From kernel32, as windows.h declares it: windows.h itself is not included,
// its macros would rename helpers here (CreateFile()).
struct _EXCEPTION_POINTERS;
extern "C" __declspec(dllimport) long(__stdcall* __stdcall SetUnhandledExceptionFilter(
    long(__stdcall* filter)(_EXCEPTION_POINTERS*)))(_EXCEPTION_POINTERS*);
extern "C" __declspec(dllimport) int __stdcall SetFileAttributesW(const wchar_t* name,
                                                                  unsigned long attributes);
#endif

// Qt's switch for the menus' letters (Alt+F): on by default but on Apple's
// systems, where Qt's menus have none (qkeysequence.cpp, Qt 6.12.1). Not in
// Qt's headers: declared as its documentation says.
QT_BEGIN_NAMESPACE
Q_GUI_EXPORT void qt_set_sequence_auto_mnemonic(bool b);
QT_END_NAMESPACE

namespace tsuzuku {

namespace {

// How long the page shown as a book opens is held in the tests where it is
// not to be seen long enough (M30-08): longer than any test, as quick or slow
// as the window is (its own a tenth of a second, M30-17).
constexpr int kNotWithinTheTestMs = 600000;

// The menus with their letters while the guard lasts, as on Windows and
// Linux, also on macOS (M31.5-02): Qt's own default there is none, Alt and a
// letter then opening no menu. Back to Qt's default after.
[[nodiscard]] auto MenuLettersOn()
{
    qt_set_sequence_auto_mnemonic(true);
    return qScopeGuard([] {
#ifdef Q_OS_APPLE
        qt_set_sequence_auto_mnemonic(false);
#else
        qt_set_sequence_auto_mnemonic(true);
#endif
    });
}

#ifdef Q_OS_WIN
// Another module's filter for the unhandled exceptions (M10-02); never called.
long __stdcall OtherModulesFilter(_EXCEPTION_POINTERS* /*exception*/)
{
    return 0;
}
#endif

// Answers the question to restart as told, and records the settings it named.
class RestartAnswering : public MainWindow {
public:
    using MainWindow::MainWindow;

    QList<QStringList> asked;
    bool answer = false;

protected:
    bool AskToRestart(const QStringList& settings) override
    {
        asked << settings;
        return answer;
    }
};

// Deletes path: for QTRY_VERIFY(), which waits until nothing reads it (its
// thumbnail, the page), as an open file cannot be deleted on Windows, and
// then asks again: deleted already, it is true then too.
bool Deleted(const QString& path)
{
    return QFile::remove(path) || !QFileInfo::exists(path);
}

// Whether the image information of window shows the image of name, read.
bool IsImageInfoOf(MainWindow& window, const QString& name)
{
    auto* dialog = window.findChild<ImageInfoDialog*>();
    return dialog != nullptr && !dialog->IsLoading() &&
           dialog->GetText().startsWith(QStringLiteral("Name: %1\n").arg(name));
}

// Records the widgets it watches as they are hidden, in that order.
class HideRecorder : public QObject {
public:
    QList<QObject*> hidden;

protected:
    bool eventFilter(QObject* watched, QEvent* event) override
    {
        if (event->type() == QEvent::Hide) {
            hidden << watched;
        }
        return false;
    }
};

// A hidden folder made in parent, its path: on Windows by its attribute, as
// AppData is; elsewhere by its name, starting with '.'.
QString MakeHiddenFolder(const QString& parent)
{
#ifdef Q_OS_WIN
    const QString path = parent + QStringLiteral("/隱藏");
    QDir().mkpath(path);
    constexpr unsigned long kHidden = 0x2;  // FILE_ATTRIBUTE_HIDDEN
    SetFileAttributesW(reinterpret_cast<const wchar_t*>(QDir::toNativeSeparators(path).utf16()),
                       kHidden);
#else
    const QString path = parent + QStringLiteral("/.隱藏");
    QDir().mkpath(path);
#endif
    return path;
}

// Whether an item of the folder tree is drawn faint: its icon in the
// disabled colour (docs/milestones/M28.5-left-bar.md, 設計重點 4.2).
bool IsFaint(const QModelIndex& index)
{
    const QSize size(16, 16);
    return index.isValid() &&
           index.data(Qt::DecorationRole).value<QIcon>().pixmap(size).toImage() ==
               ThemedIcon(QStringLiteral("folder")).pixmap(size, QIcon::Disabled).toImage();
}

// Chooses the other language in the settings dialog.
void SwitchLanguage(QWidget& dialog)
{
    auto* language = dialog.findChild<QComboBox*>(QStringLiteral("languageCombo"));
    QVERIFY(language != nullptr);
    language->setCurrentIndex(language->currentIndex() == 0 ? 1 : 0);
}

}  // namespace

class TestMainWindow : public QObject {
    Q_OBJECT

private slots:
    void dataFiles_ofALaterVersionAtStart_toldNotSaved();
    void bookmarks_invalidAtStart_toldWithTheBackupName();
    void settings_unreadableAtStart_toldNotSaved();
    void settings_cannotBeWritten_toldOnce();
    void dataFiles_cannotBeWritten_toldOnceAndTriedAgainAtClose();
    void init();
    void construct_default_hasMenusToolBarViewsAndStatusBar();
    void statusBar_default_hasNoSizeGrip();
    void toolBar_navigationActions_useTheThemedIcons();
    void toolBar_fontSizes_growTheIconsInStepsOfEight();
    void statusBar_fontSizes_errorIconAsTheToolBars();
    void toolBar_viewingButtons_followTheMode();
    void toolBar_modeButtons_theModeShownPressed();
    void toolBar_modeButtons_modeSwitched_stayInPlace();
    void toolBar_zoomInTheThumbnailMode_changesTheThumbnailSize();
    void toolBar_zoomInThePreviewMode_zoomsThePage();
    void toolBar_displayModeButton_showsAndSetsTheMode();
    void toolBar_contextMenu_offersNoWayToHideIt();
    void toolBar_tooltips_theNamesWithTheirFirstKeys();
    void toolBar_tooltips_shortcutChanged_sayTheNewFirstKey();
    void toolBar_zoomTooltips_followTheMode();
    void close_savesWindowGeometry();
    void exitKeys_altF4OrCtrlQ_closeTheWindowAndSave_data();
    void exitKeys_altF4OrCtrlQ_closeTheWindowAndSave();
    void shortcuts_earlierVersion_convertedOnceAndSaved();
    void construct_restoresSavedGeometry();
    void settingsResetNotice_showsBackupFileName();
    void translation_showsChineseMenus();
    void navigate_folder_showsLocationInTitleAndToolBar();
    void navigate_folder_showsItemCountsInStatusBar();
    void select_image_showsSizeInStatusBar();
    void select_image_showsItsDimensionsOnceItsThumbnailIsMade();
    void select_severalItems_showsCountAndSizeOfTheFilesInStatusBar();
    void thumbnailSize_changedInTheView_isCheckedInTheMenuAndSaved();
    void viewMenu_thumbnailSizeStep_changesTheView();
    void viewMenu_showFilenames_togglesTheNamesAndIsSaved();
    void construct_namesHiddenInSettings_startsWithoutNames();
    void menus_fileAndEdit_haveTheFileOperations();
    void contextMenu_forItems_hasTheItemActions();
    void contextMenu_forEmptySpace_hasTheViewActions();
    void contextMenu_forEmptySpace_makesANewFolder();
    void contextMenu_archive_hasTheEncodingsOfItsNames();
    void contextMenu_nameEncodingChosen_listsTheArchiveFromItsTop();
    void contextMenu_nameEncodingChosen_backDoesNotGoToItsOldPaths();
    void contextMenu_namesInUnicode_noEncodingToChoose();
#if !defined(Q_OS_WIN) && !defined(Q_OS_MACOS)
    void itemsReady_namesNotUtf8_toldOnceAVisit();
#endif
    void contextMenu_archive_encodingsLetterOfItsOwn();
    void contextMenu_folderNamedAsAnArchive_noEncodingsOfNames();
    void locationField_deleteKey_isNotTheDeleteShortcut();
    void locationField_changedDeleteShortcut_isNotTheDeleteShortcut();
    void locationField_cutCopyPaste_editTheText();
    void locationField_changedCutCopyPaste_doNotWorkOnFiles();
    void locationField_enterAndEscape_areNotShortcuts();
    void zoomField_enterAndEscape_areNotShortcuts();
    void imageInfo_keyAgain_closesIt();
    void errorList_keyAgain_closesIt();
    void locationField_folderTypedAndEnter_opensItAsSet();
    void locationField_imageTypedAndEnter_opensItAsSet();
    void locationField_enterWithNothingTyped_onlyGivesTheKeysBack();
    void locationField_draggedOnTheClickIntoIt_selectsWhatItWentOver();
    void locationField_typing_keysEditTheText();
    void locationField_shortcut_hasTheKeysItsTextSelected();
    void locationField_shortcutTopBarAutoHidden_shownWhileTyping();
    // The search (docs/milestones/M16.6-thumbnail-search.md).
    void searchField_typing_keysEditTheText();
    void searchField_fileOperationOnEnter_eitherEnterIsTheTexts();
    void search_editMenuItem_opensTheSearchBar();
    void statusBar_searching_countsTheItemsFound();
    void statusBar_searchingWithNothingListed_noSearchResults();
    void search_imageOpened_previewHasTheWholeFolderAndTheSearchStays();
    void search_pageLeftNotFound_closesTheSearchAndSelectsThePage();
    void locationField_goneElsewhereWhileTyping_showsWhereItIs();
    void locationField_escape_showsTheLocationAgain();
    void locationField_focusElsewhere_showsTheLocationAgain();
    void locationField_whileTyping_theAutoHiddenBarsStay();
    void locationField_sideButtonsOverIt_keysStayWithTheView();
    void locationField_fileDroppedOnIt_opensAsAnywhere();
    void locationField_clickedWhileTypingTheScale_hasTheKeys();
    void settingsAction_isInTheFileMenuWithCtrlComma();
    void applySettings_fontSize_appliesToTheWholeInterface();
    void settingsDialog_fontSize_appliesWhenItCloses();
    void settingsDialog_languageChanged_asksToRestart();
    void settingsDialog_restartLater_isNotAskedAgainWithoutAChange();
    void settingsDialog_languageToTheSystemsRunning_isNotAskedToRestart();
    void settingsDialog_changedAndBack_doesNotAsk();
    void settingsDialog_logFilesToo_areNamedWithTheLanguage();
    void applySettings_advanced_reachTheSchedulerServiceAndLoader();
    void applySettings_archiveMemoryLimit_reachesTheSolidArchiveCache();
    void applySettings_useTrashOff_renamesDelete();
    void applySettings_thumbnailSizeAndNames_followTheSettings();
    void applySettings_filenameFontSize_appliesAtOnce();
    void bringToFront_minimized_isRestoredAndActive();
    void navigationActions_afterNavigating_followTheHistory();
    void activate_folder_entersIt();
    void activate_archive_entersIt();
    void navigate_archive_isTheOneBeingRead();
    void navigate_compressedTar_listedAsTheOneBeingRead();
    void activate_image_showsItInThePreviewMode();
    void previewMode_leaving_returnsToTheThumbnailsWithTheImageSelected_data();
    void previewMode_leaving_returnsToTheThumbnailsWithTheImageSelected();
    void previewMode_mouseBackButton_returnsToTheThumbnails();
    void previewMode_cursorHiddenByKeys_sideButtonOrSliderWheelShowsIt();
    void previewMode_cursorHiddenByKeys_pressTakenByTheWindowShowsIt();
    void previewMode_nextFolderWithoutImages_showsItInTheThumbnails();
    void thumbnailMode_altArrows_goToEveryFolderBesideIt();
    void thumbnailMode_ctrlArrowsInTheLocationField_moveTheCursor();
    void thumbnailMode_noFolderOpen_folderItemsAreDisabled();
    void toasts_lastFolderHint_keepsTheStatusBarAndGoesWithTheFolder();
    void toasts_previewMode_showTheFolderGoneToAndTheEnds();
    void toasts_fileOperationGoingOn_givesWayToWhatCameOfIt();
    void toasts_sliderThumbnails_doNotCoverThem();
    void loadingIndicator_previewMode_atTheBottomLeftOverTheSliderThumbnails();
    void loadingIndicator_folderListed_waitsUntilItIsListed();
    void loadingIndicator_pagesOfEachMode_waitUntilShown();
    void loadingIndicator_fileOperation_waitsWhileItRuns();
    void loadingIndicator_narrowWindow_toastsRightOfIt();
    void readingMode_animation_toolBarStatusBarAndMenuOfItsOwn();
    void readingMode_animationSpeedOrAutoplay_sharedWithThePreviewMode();
    void readingMode_animationPausedAndScrolledBack_copiesTheFrameShown();
    void readingMode_contextMenuWhileAnAnimationPlays_hasPlayOrPause();
    void applySettings_animationSettings_theReadingModesToo();
    void applySettings_shrinkOnly_reachesBothModes();
    void applySettings_autoRotation_reachesThePreviewMode();
    void applySettings_widePageRatio_reachesThePreviewModeInHundredths();
    void applySettings_previousFolderPage_reachesBothModes();
    void applySettings_pageBackground_reachesBothModesAndTheErrorText();
    void goMenu_eachMode_hasItsFolderItems();
    void previewMode_nextFolderCannotBeOpened_showsWhyInTheThumbnails();
    void previewMode_leavingAPageInAnArchive_selectsIt();
    void previewMode_key2_showsTheCurrentImageOrTheFirst();
    void previewMode_key2WithoutImages_saysSo();
    void previewMode_key2WhileListing_saysNothingYet();
    void previewMode_fileActions_workOnThePageShown();
    void previewMode_lastPageGone_showsTheNewLastPage();
    void previewMode_doublePageLastSpreadGone_showsTheNewLastSpread();
    void readingMode_enteredAgainAfterPagesWentInThePreviewMode_showsAPageOfTheList();
    void previewMode_navigationActions_backAndUpLeaveAndForwardIsOff();
    void previewMode_failedPage_isReportedToTheErrorCenter();
    void previewMode_statusBar_showsThePageItsNameAndTheZoom();
    void previewMode_longerName_isShownWholeAtOnce();
    void previewMode_failedPage_showsNoZoom();
    void previewMode_openedImage_showsItsNumberOnceItsFolderIsListed();
    void previewMode_longName_isShortenedInTheMiddle();
    void previewMode_statusBar_keepsItsHeight();
    void previewMode_entering_scalesThePageForTheRoomLeftByThePageSlider();
    void previewMode_pageSliderDragged_showsThePageWhenLetGo();
    void previewMode_pageSliderClicked_goesThereWithTheFirstPageOnTheLeft();
    void previewMode_goToPage_keysMoveTheSliderUntilEnter();
    void previewMode_goToPage_escOrTheFocusElsewhere_cancels();
    void previewMode_goToPage_pageNumberClickedWhileTypingTheScale_startsIt();
    void previewMode_goToPage_clickOnThePage_onlyCancels();
    void previewMode_goToPage_thumbnailClicked_goesThere();
    void previewMode_goToPage_thumbnailDoubleClicked_goesThereOnly();
    void previewMode_goToPage_wheelAnywhere_movesTheTargetNotThePage();
    void previewMode_goToPage_thumbnailsDragged_moveTheTargetLetGoStillChoosing();
    void previewMode_goToPage_emptyPlaceOrAnotherButton_cancels();
    void previewMode_goToPage_sliderThumbnailsOff_hintWithoutTheClick();
    void previewMode_sliderDragged_thumbnailsLetTheMouseThrough();
    void doublePage_goToPage_thumbnailClicked_goesToItsSpread();
    void previewMode_goToPage_autoHiddenBottomBar_isShownMeanwhile();
    void previewMode_goToPage_sliderThumbnailsOff_movesOnlyTheHandle();
    void previewMode_goToPage_sliderDragged_letGoStillChoosing();
    void previewMode_goToPage_sliderDraggedEscape_cancelsTheKeysToo();
    void previewMode_goToPage_otherWindowActive_cancels();
    void previewMode_goToPage_fullScreen_cancels();
    void previewMode_goToPage_bottomBarHiddenAgain_cancels();
    void previewMode_goToPage_windowResized_cancels();
    void previewMode_goToPage_fileOperationKeys_doNothing();
    void previewMode_pageSliderPressed_showsThumbnailsAgainstIt();
    void previewMode_windowResizedWhileDraggingTheSlider_cancelsTheDrag();
    void previewMode_escapeWhileDraggingTheSlider_cancelsWithoutLeaving();
    void previewMode_sliderThumbnailsOff_areNotShown();
    void previewMode_leftWhileDraggingTheSlider_endsTheDrag();
    void previewMode_goToPageWhileDraggingTheSliderOrOnOnePage_doesNothing();
    void previewMode_otherWindowWhileDraggingTheSlider_endsTheDrag();
    void previewMode_relistedWhileDraggingTheSlider_endsTheDrag();
    void previewMode_wheelOverThePageSlider_turnsThePages();
    void menus_thumbnailMode_showItsItemsOnly();
    void menus_previewMode_showItsItemsOnly();
    void goMenu_readingDirection_keepsTheItemsAndTheirKeys();
    void displayModeMenu_newItems_inTheOrderOfFigure4();
    void displayModeMenu_shrinkOnly_theSettingOfBothModes();
    void displayModeMenu_directionAndAutoRotate_savedAndApplied();
    void menus_nextAndPreviousPage_sayPageDownAndUp();
    void folderKeys_altDownAndUp_theFoldersInEachMode();
    void folderKeys_altDownAndUpInTheSearchField_goThereAndCloseTheSearch();
    void menus_globalKeysChanged_theThreeModesShowThem();
    void arrowKeys_setting_thePreviewModesOnly();
    void viewMenu_modeItems_checkTheModeShown();
    void displayModeMenu_followsAndSetsTheDisplayMode();
    void previewContextMenu_hasTheViewingItems();
    void contextMenus_backToThumbnails_showsTheKeyOfLeaving();
    void previewContextMenu_animation_hasPlayOrPause();
    void previewContextMenu_closedByALeftPressOnThePage_pressNotGivenAgain();
    void previewContextMenu_newItems_theMenusActionsWithTheirKeys();
    void previewContextMenu_newItems_doWhatTheMenusDo();

    // The double page (M13).
    void doublePage_statusBar_showsTheSpreadsPagesAndNames();
    void doublePage_keyD_turnsItOnAndSavesTheSetting();
    void doublePage_displayModeMenu_hasTheDoublePageAndTheShift();
    void doublePage_history_recordsTheFirstPageOfTheSpread();
    void doublePage_contextMenu_onThePageClicked();
    void doublePage_contextMenuImageInfo_showsThePageClicked();
    void doublePage_contextMenuWhilePagesListedAgain_imageInfoOfThePageClicked();
    void doublePage_pageSlider_aPositionForEachSpread();
    void doublePage_goToPage_keysMoveBySpreadsDigitsAreAPageNumber();
    void doublePage_goToPage_pairedAgainMeanwhile_goesToThePageTyped();
    void doublePage_twoAnimations_statusBarShowsBothFramesAndPlaysBoth();
    void doublePage_settings_areAppliedAtOnce();
    void doublePage_openedAtAPage_showsItsSpreadOnceListed();
    void doublePage_keysCAndW_switchTheRulesAndSaveThem();
    void animation_page_showsItsControlsInTheBars();
    void animation_controls_autoplayLoopPlayAndSpeedInTheToolBar();
    void fullScreen_toggled_comesBackToTheWindowAsItWas();
    void fullScreen_escapeInThePreviewMode_leavesFullScreenFirst();
    void fullScreen_altEnter_togglesItAsF11();
    void fullScreen_altEnterOfKeypad_togglesItAsTheMainOne();
    void fullScreen_escapeTakenOffLeaving_onlyLeavesFullScreen();
    void fullScreen_mouseStill_pointerHidesAfterAWhile();
    void hideCursorIfIdle_whereThePointerIsUsed_itStays();
    void hideCursorIfIdle_fullScreenWithTheBarsShown_onlyOverThePage();
    void readingMode_doubleClick_togglesFullScreen();
    void globalShortcuts_eachModeAndTheLocationField_reachTheirActions();
    void modeSwitch_betweenPreviewAndReading_noEmptyFrameBetween();
    void modeSwitch_toTheThumbnailsBeforeThePageIsShown_thumbnailsAtOnce();
    void modeSwitch_imageOpenedFromTheReadingMode_thawedOnceItsPageIsShown();
    void hideCursorIfIdle_pointerOverAnotherWindowOfTheProgram_staysAndComesBack();
    void hideCursorIfIdle_pointerInUse_triesAgainAfterAWhile();
    void fullScreen_switchingBetweenThePageModes_hiddenPointerStaysHidden();
    void fullScreen_escapeInTheThumbnailMode_leavesIt();
    void fullScreen_doubleClickWithoutClickToTurn_togglesIt();
    void fullScreen_closed_savesTheWindowAsItWasBefore();
    void fullScreen_enteredByTheSystem_closedSavesTheWindowAsItWasBefore();
    void controlBars_autoHidden_leaveTheWindowToThePage();
    void controlBars_mouseAtTheirPlace_floatOverThePageWithoutMovingIt();
    void controlBars_tab_showsAndHidesThem();
    void controlBars_tab_shownByTheLayout_staysAsItIs();
    void controlBars_tab_oneShownOneAutoHidden_onlyTheAutoHiddenOne();
    void controlBars_tab_hiddenAgain_otherModeWindowStateOrSettings();
    void controlBars_fullScreen_followTheLayout();
    void controlBars_thumbnailMode_shownWhateverTheLayout();
    void layoutMenu_previewAndReadingModesOnly_aCheckForEachBar();
    void layoutMenu_checked_appliedAtOnceAndWritten();
    void layoutMenu_settingsChanged_checksAsSet();
    void iconBar_thumbnailMode_shownBesideTheThumbnailsWhateverTheLayout();
    void iconBar_shownByTheLayout_besideThePageAboveItsSlider();
    void iconBar_autoHidden_floatsAtTheLeftEdgeWithoutMovingThePage();
    void iconBar_autoHidden_overThePageOnlyNotCalledFromItsSlider();
    void controlBars_corners_theTopAndBottomOnesNotTheLeftOne();
    void controlBars_overTheLeftBarShown_noOtherCalledOut();
    void controlBars_leftBarFloating_theFloatingOnesStayAndHideTogether();
    void iconBar_tab_showsAndHidesItWithTheOtherAutoHiddenBars();
    void leftPanel_iconClicked_opensAndClosesAFloatingPanel();
    void leftPanel_notPinned_pressOutsideOrEscClosesItOnly();
    void leftPanel_notPinned_viewMenuFolderTreeClosesIt();
    void leftPanel_pinned_besideTheContentOpenUntilItsButton();
    void leftPanel_autoHiddenBar_goesWithItOrPinnedComesBackWithIt();
    void leftPanel_width_draggedWithinItsLimitsAndRemembered();
    void leftPanel_pinnedAndOpen_openAgainAtTheStart();
    void folderTreeAction_menuAndKey_eachModeTheBarFloatsWithIt();
    void immersiveMode_entered_fullScreenEveryBarAutoHidden();
    void immersiveMode_left_eachWayBackToTheWindowBefore();
    void immersiveMode_leftByF11FromFullScreen_fullScreenChecked();
    void immersiveMode_thumbnailMode_fullScreenItsBarsShownKeptAcrossTheModes();
    void immersiveMode_mouseActionSetToIt_entersIt();
    void folderTree_followsTheLocation_expandedSelectedAndSeen();
    void folderTree_opened_drawnOnceAtTheLocation();
    void folderTree_pinnedOpenAtStart_drawnOnceAtTheLocation();
    void folderTree_shownBeforeALocation_followsItInSight();
    void folderPanel_title_theLocationsNameItsPathInTheTooltip();
    void folderTree_locationInAHiddenFolder_listedThroughItWhileThere();
    void folderTree_doubleClick_thumbnailModeOpensAsAThumbnailsFolder();
    void folderTree_doubleClick_modesOfPagesGoThereTheirWay();
    void folderTree_click_selectsOnlyTheKeysInTheTree();
    void folderTree_keys_moveWithoutOpeningEnterOpens();
    void folderTree_ctrlF_inTheTreeItsFindBarInTheThumbnailsTheirSearch();
    void folderTree_find_typedSelectsAMatchEnterTheNextNothingOpened();
    void folderTree_findTyped_foundFromTheTopWithoutAHint();
    void leftPanel_themeChanged_shadowInTheNewThemesColour();
    void folderTree_find_matchShownLater_noLongerSaysNone();
    void folderTree_refresh_drivesReadAgain();
    void folderTree_locationOnADriveNotInTheTree_drivesReadAgain();
    void folderTree_find_panelClosed_theBarClosedWithIt();
    void folderTree_find_countAndPartsFollowTheTree();
    void folderTree_find_historyItsOwnKeptForTheNextTime();
    void folderTree_find_narrowPanel_wideEnoughForTheBarWhileOpen();
    void folderTree_find_longCountAtTheNarrowest_panelWidensForIt();
    void folderTree_renameEditor_fileOperationKeysAreItsOwn();
    void folderTree_collapseAllThenLocate_backDownToTheLocation();
    void folderTree_folderMadeAndRefreshed_theTreeFollows();
    void folderTreeMenu_items_asTheThumbnailsEnabledAsTheyCan();
    void folderTree_locationAndFoldersHoldingIt_notRenamedOrDeletedAHintInstead();
    void undo_aModeOfPages_theTreesRenameUndoneThere();
    void redo_bothKeys_theRenameDoneAgainWithAHint();
    void renameAndMove_inTsuzuku_historyAndBookmarksFollow();
    void folderTree_newFolder_madeInItsItemItsNameEdited();
    void folderTree_f2AndDelete_theTreesItemNotTheThumbnails();
    void folderTree_dragOver_takesAFolderRefusesWhatCannotTakeThem();
    void folderTree_drop_movesTheItemsThereTheTreeFollows();
    void folderTree_dropOnADriveNameTaken_askedAsMoving();
    void folderTree_dragOverACollapsedFolder_expandedAfterAMoment();
    void controlBars_alt_showsTheTopOnesForTheMenus();
    void controlBars_altThenMenusLeft_hideWithoutTheMouse();
    void controlBars_altWithAnotherKey_topBarStaysHidden();
    void controlBars_altAlone_menuBarHasTheKeys();
    void controlBars_altAndAMenuLetter_opensItsMenuWithTheBar();
    void controlBars_tab_stayWhileTheMouseMovesOverThePage();
    void controlBars_oneInUse_othersHideAsUsual();
    void menus_closedByAPressOnThePage_givenAgainOnlyWhereItDoesNothing();
    void goToPage_topBarFloats_thumbnailsStayAgainstTheSlider();
    void goToPage_hint_saysATouchpadSwipesSideways();
    void goToPage_hint_startsWithHowToGo();
    void controlBars_menuOpenedAndClosedWithTheMouseStill_topBarStays();
    void controlBars_windowLeftAfterAMoveWhileMenuOpen_topBarHidesAfterTheMenu();
    void controlBars_mouseOverAMenuOverThePage_topBarHidesAfterTheMenu();
    void controlBars_mouseOverAMenuAtTheLeftEdge_noBarCalledOut();
    void controlBars_statusBarHidden_toastsAreSeen();
    void previewSettings_areAppliedToThePageAndAtOnce();
    void previewSettings_displayModeAndDirectionChosenInThePreview_areSaved();
    void previewSettings_customScale_appliedShownAndSaved();
    void previewSettings_interpolation_isAppliedToThePages();
    void previewSettings_interpolationChosenInThePreview_isSavedAndNamed();
    void previewSettings_animation_areAppliedAndThoseChosenSaved();
    void previewSettings_animationFramesAtOnce_followTheSettingWithinTheThreads();
    void previewSettings_animationTooSlow_isAppliedAtStartAndOnceChanged();
    void sortMenu_savedOrder_isCheckedAndChangesOrder();
    void sortMenu_changed_isSavedWithoutClosing();
    void sortMenu_numbersByValueOff_sortsCharacterByCharacter();
    void showHiddenItems_turnedOnAndOff_listsThemOrNot();
    void searchOptions_toggled_savedAndShownAgain();
    void searchConditions_shown_savedAndShownAgain();
    void searchExclude_whileLookingIntoFolders_statusSaysSearching();
    void subfolderSearch_statusBar_saysWhereTheyWereFound();
    // Browsing the results (docs/milestones/M29-search-covers-sort.md,
    // M29-02).
    void browseResults_folderOpened_nextAndPreviousAreTheResults();
    void browseResults_tagClicked_backToTheResultsTheOneLeftSelected();
    void browseResults_tagClosed_theFoldersBesideAgain();
    void browseResults_folderSearchedAlone_keptAndShownAgainComingBack();
    void browseResults_previewMode_nextFolderIsTheNextResult();
    void browseResults_up_backToTheResultsFromAResultOnly();
    void switchMode_imageInASubfolderResult_itsFoldersPages_data();
    void switchMode_imageInASubfolderResult_itsFoldersPages();
    void resultsTag_textWithAnAmpersand_shownAsWritten();
    void bookmarksForDrag_imageInASubfolderResult_itsPage();
    void browseResults_upWithTheirPlaceGone_upAsUsual();
    // Code review (high) of M29-01, M29-02.
    void searchExclude_refreshWithAFolderSelected_searchStays();
    void searchExclude_subfolderChanged_lookedIntoAgain();
    void subfolderSearch_stoppedAtTheLimit_saysSoForAWhileOrUntilChanged();
    void partlySearched_driveFolderOrArchive_namesWhatItIs();
    void subfolderSearch_folderOpened_backShowsTheResults();
    void subfolderSearch_imageOpened_itsFoldersPagesEscBackToTheResults();
    void subfolderSearch_imageOpened_backToThumbnailsOfTheMenusToTheResults();
    void subfolderSearch_imageOpened_thumbnailModeToTheResults();
    void subfolderSearch_imageOpened_backAndUpInThePageModes();
    void subfolderSearch_imageOpenedThenAnotherFolder_escToItsThumbnails();
    void subfolderSearch_imageInTheLocation_shownWithoutLeaving();
    void subfolderSearch_openContainingFolder_goesThereSelectingIt();
    void subfolderSearch_refresh_walksAgain();
    void subfolderSearch_renamedInTheResults_followsSelected();
    void searchHistory_enterOrAResultOpened_keptForTheNextTime();
    void groupMenu_viewAndContextMenus_onlyForTheResults();
    void groupMenu_toggled_groupsTheResultsAndIsSaved();
    void showHiddenItemsOff_hiddenImageOpened_isShown();
    void showHiddenItemsTurnedOff_onAHiddenPage_showsThePageInItsPlace();
    void shortcuts_changedInSettings_areApplied();
    void mouseSideButtons_overStatusBar_moveBackAndForward();
    void mouseSideButtons_overListAndLocation_moveBackAndForward();
    void mouse_middleButton_togglesFullScreenOnThePages();
    void mouse_actionsSet_doneWhenTheyCanBe();
    void mouse_globalAndAnimationActions_doneByTheModesView();
    void mouse_sideButtonPressedTwiceQuickly_doesItTwice();
    void openPaths_folder_showsIt();
    void openPaths_image_showsItInThePreviewMode();
    void openPaths_folderInThePreviewMode_showsItInTheThumbnails();
    void openPaths_archive_entersIt();
    void openPaths_fileInArchive_selectsItInItsFolder();
    void openPaths_archiveWithPages_listsThem();
    void openPaths_imageInArchive_showsItInThePreview();
    void applySettings_filenameEncodingChanged_readsTheArchiveAgain();
    void applySettings_filenameEncodingChanged_pageInArchive_showsItsRoot();
    void openPaths_missingPath_showsError();
    void bookmarkStar_thumbnailMode_bookmarksTheFolder();
    void bookmarkStar_bookmarked_editsInsteadOfAddingAgain();
    void bookmarkStar_previewMode_bookmarksThePageAndItsMode();
    void bookmarkStar_lastFolderChosen_putsTheBookmarkThere();
    void addBookmark_ctrlD_isTheStar();
    void bookmarkStar_noLocation_isDisabled();
    void bookmarksBar_default_isHiddenAndShownBelowTheToolbar();
    void showBookmarksBar_toggled_hidesItAndRemembers();
    void bookmarksBar_bookmarkOfAFolder_opensIt();
    void bookmarksBar_bookmarkOfAPage_opensThePageInItsMode();
    void bookmarksBar_escWhileDraggingInThePreviewMode_cancelsTheDragOnly();
    void bookmarksBar_topBarsAutoHidden_hiddenAndShownWithThem();
    void destroy_withBookmarks_theBarGoesBeforeTheBookmarks();
    void bookmarksMenu_opened_hasItsActionsThenTheBookmarks();
    void bookmarksMenu_noBookmarks_hasItsActionsOnly();
    void bookmarksMenu_bookmark_opensIt();
    void bookmarksMenu_letters_eachOnce();
    void menus_everyMode_lettersEachOnce();
    void folderTree_focused_theModesZoomAndFolderKeysWork();
    void bookmarksBar_contextMenu_endsWithTheManagerAndTheBar();
    void bookmarksMenu_rightClickABookmark_itsContextMenu();
    void bookmarkManager_menu_opensItNotModal();
    void contextMenu_onAFolderOrArchive_bookmarksIt();
    void contextMenu_onAnImage_noBookmark();
    void bookmarkStar_doublePageTurnedOn_followsTheFirstOfTheSpread();
    void bookmarkStar_shortcutChanged_tooltipSaysTheNewKey();
    void bookmarkStar_clickedWithTheBubbleOpen_closesItOnly();
    void bookmarkStar_removedWithTheLocationTwice_takesBothAway();
    void itemDrag_ontoAFolderOfTheThumbnails_movesThemThere();
    void itemDrag_ontoTheBookmarksBar_addsThemThere();
    void itemDrag_fileOperationRunning_theFoldersTakeNone();
    void itemDrag_overItselfOrElsewhere_forbiddenOnlyWhereItCannotGo();
    void itemDrag_image_inTheWindowOverTheThumbnailsNotOverTheBookmarksBar();
    void folderTreeDrag_ontoAFolderOfTheTree_movedAndUndone();
    void folderTreeDrag_ontoAThumbnailsFolderFromAFloatingPanel_moved();
    void folderTreeDrag_theLocationOrAFolderHoldingIt_onlyBookmarked();
    void folderTreeDrag_previewMode_movedThere();
    void folderTreeDrag_readingModeIntoTheFolderShown_treeFollowsPagesKept();
    void emptyFolder_pathTypedOrMiddleClicked_backspaceGoesUp();
    void bookmarksBar_tabInTheThumbnails_keysStayOffTheBar();
    void bookmarkManager_openABookmark_closesAndGoesThere();
    void destroy_withTheBookmarkManager_itGoesBeforeTheBar();
    void openPaths_several_opensFirst();
    void openActions_default_haveShortcuts();
    void drop_localFiles_opensFirst();
    void drop_webAddress_isRefused();
    void openLastLocation_existing_opensIt();
    void openLastLocation_uncleanPath_isCleaned();
    void openLastLocation_gone_showsTheWelcomeScreen();
    void openLastLocation_none_showsTheWelcomeScreen();
    void welcome_noLocation_listsTheNewestBooksAsTheyChange();
    void welcome_previewAndReading_offUntilThereIsALocation();
    void welcome_book_opensItsPageInItsMode();
    void welcome_allHistoryLink_opensTheWindowWithItsKey();
    void welcome_userGuide_opensThisVersionsGuideInItsLanguage();
    void userGuide_systemsLanguage_itsGuide();
    void helpMenu_userGuide_firstWithF1OpensTheGuide();
    void welcome_shortcutsLink_opensTheSettingsOnTheKeys();
    void welcome_enterOnABookOrALink_opensIt();
    void startup_welcome_showsItWithoutOpening();
    void startup_lastFolder_opensItInTheThumbnailsWhateverTheMode();
    void startup_lastLocation_opensThePageInItsMode_data();
    void startup_lastLocation_opensThePageInItsMode();
    void startup_lastLocationThumbnails_choosesTheItemAgain();
    void startup_lastLocationGone_welcomeAndToast_data();
    void startup_lastLocationGone_welcomeAndToast();
    void startup_pathsGiven_openThemWhateverTheChoice();
    void close_eachMode_keepsHowItWasShown();
    void close_withLocation_savesLastLocation();
    void thumbnails_failedImages_areReportedAndClearedOnNavigation();
    void isLoading_untilTheFirstScreenIsShown();
    void isLoading_openedImage_untilItsPageIsShown();
    void isLoading_previewLeftWhileOpening_finishesWithTheThumbnails();
    void debugOverlay_keyGiven_showsItInThePreviewModeAndIsSaved();
    void debugOverlay_onInSettings_isShownInThePreviewMode();
    void cacheSettings_areAppliedAtStartAndWhileRunning();
    void pixelLimit_changed_letsThePagesKeptGo();
    void pixelLimit_raised_thumbnailsTooLargeMadeWithoutRefreshing();
    void readingHistory_pageShown_isRecordedWithItsFolder();
    void readingHistory_bookOpenedAgain_keepsItsPageUntilAnotherIsShown();
    void readingHistory_pageAsTheBookOpenedSeenAWhile_recorded();
    void readingHistory_readingModeOpenedAtALaterPage_heldAsWell();
    void foldersChanged_coversOfTheFoldersAbove_madeAgain();
    void readingHistory_lastPageShown_recordedReadToTheEndUntilTurnedBack();
    void readingHistory_doublePageLastSpread_recordedReadToTheEnd();
    void readingHistory_readingModeAtTheEnd_recordedReadToTheEnd();
    void readingHistory_openedImage_isRecordedOnceItsFolderIsListed();
    void readingHistory_pagesTheSliderPassesOver_areNotRecorded();
    void readingHistory_thumbnailMode_recordsNothing();
    void readingHistory_leavingMovingOnOrClosing_writesAtOnce();
    void readingHistory_savedBefore_isLoaded();
    void historyMenu_entries_showNamesAndPagesNewestFirst();
    void historyMenu_sameNames_showTheFolderAbove();
    void historyMenu_empty_saysSoAndCannotBeCleared();
    void historyMenu_entry_opensItsPageInThePreviewMode();
    void historyMenu_entryWhileReadingAnother_opensItsPage();
    void historyMenu_pageGone_opensThePageAtItsPlace();
    void historyMenu_bookReadToTheEnd_opensAtTheFirstPage();
    void historyMenu_folderWithoutImagesNow_saysSo();
    void historyMenu_clear_asksAndForgetsTheEntries();
    void historyMenu_sameNameOnlyPastTheTen_showsTheNameAlone();
    void allHistory_key_opensTheWindowOnce();
    void allHistory_entryOpened_opensItsPageAndCloses();
    void readingHistory_limitOfTheSettings_appliedBeforeLoading();
    void readingHistory_limitLowered_appliedOnceTheSettingsClose();
    void thumbnails_bookReadLast_showsThePageReadTo();
    void toasts_folderNoLongerInItsParent_saysSoInBothModes();
    void imageInfo_ctrlI_showsTheCurrentImageAndFollowsIt();
    void imageInfo_action_isForImagesAndInTheMenus();
    void imageInfo_pageInAnArchive_showsTheArchiveAndThePathInIt();
    void errorList_ctrlE_showsTheErrorsHereAndFollowsTheLocation();
    void errorList_brokenFileRenamed_countedOnce();
    void errorList_brokenImageInASubfolderResult_countedWhileShown();
    void errorList_searchResultsShown_checkNotStartedAgain();
    void errorList_countInTheStatusBar_opensTheList();
    void errorList_doubleClick_goesToTheItemOrThePage();
    void errorList_shown_checksTheItemsNotInView();
    void errorList_backInAFolderChecked_listsItsErrorsAgain();
    void crashNotice_saysWhereTheDumpIs();
    void applySettings_crashDumps_startAndStopWritingThem();
    void readingMode_key3FromThumbnails_atTheCurrentImage();
    void readingMode_key3WithoutImages_saysSo();
    void readingMode_key1AndEscape_backToTheThumbnailsAtThePage();
    void readingMode_escapeInFullScreen_leavesFullScreenFirst();
    void readingMode_key3FromThePreview_staysOnThePageAndKey2GoesBack();
    void readingMode_pagesShorterThanHalfTheView_backOnThePageEntered();
    void readingMode_statusBarAndSlider_followThePageAtTheMiddle();
    void readingMode_pageSliderLetGo_goesToThatPage();
    void readingMode_widthChanged_isSaved();
    void readingMode_openImagesSet_imagesOpenInIt();
    void readingMode_history_recordsTheModeAndOpensInIt();
    void readingMode_settings_areApplied();
    void readingMode_widthChangedInTheSettings_statusBarAndToolBarShowIt();
    void readingMode_originalSize_shownAndSaved();
    void zoomInput_readingModeOriginalSize_startsFromTheWidthShown();
    void readingMode_failedPageSeenInBothModes_isReportedOnce();
    void readingMode_menus_showItsItemsOnly();
    void readingMode_toolBar_hasThePageWidth();
    void readingMode_contextMenu_onThePageClicked();
    void readingMode_contextMenu_newItemsInTheOrderOfFigure7();
    void readingMode_contextMenu_newItemsDoWhatTheMenusDo();
    void readingMode_contextMenuWhilePagesListedAgain_imageInfoOfThePageClicked();
    void readingMode_controlBars_autoHiddenByTheViewLayout();
    void readingMode_controlBars_floatOverThePagesWithoutMovingThem();
    void readingMode_scrollBarUnderTheMouse_noControlBarCalledOut();
    void zoomInput_previewMode_theScaleTypedIsTheCustomScale();
    void zoomInput_readingMode_theWidthTypedIsThePageWidth();
    void zoomInput_menusAndKeys_startIt();
    void readingMode_pageSliderPressed_showsThePagesThumbnails();
    void readingMode_windowResizedWhileDraggingTheSlider_cancelsTheDrag();
    void readingMode_goToPage_keysMoveTheSliderUntilEnter();
    void readingMode_fileActions_onThePageAtTheMiddle();
    void readingMode_imageRestored_goesToIt();
    void readingMode_pageDeletedOrPutBack_statusBarCountFollows();
    void openFolder_withImages_itsFirstImageInTheModeSet();
    void openFolder_withoutImages_theThumbnails();
    void openFolder_enteredInTheThumbnails_butNotGoingUp();
    void openFolder_bookReadLast_continuesAtThePageReadTo();
    void openFolder_bookReadLastInTheOtherModes_continuesThere();
    void openFolder_bookReadToTheEnd_fromItsFirstPage();
    void reportOutOfMemory_pagesAndArchiveContentsCached_theCachesLetGo();
    void openLogFolder_opened_opensTheLogFolder();
    void openLogFolder_notOpened_saysWhereItIs();
#ifdef Q_OS_WIN
    void crashHandler_replacedAsTheWindowGetsTheFocus_isPutBack();
#endif

private:
    // The Reading History menu as it is when opened (docs/milestones/
    // M10-progress-diagnostics.md, 圖 4): its items' texts.
    static QStringList OpenHistoryMenu(MainWindow& window)
    {
        auto* menu = window.findChild<QMenu*>(QStringLiteral("menuHistory"));
        if (menu == nullptr) {
            return {QStringLiteral("(no menu)")};
        }
        emit menu->aboutToShow();
        QStringList texts;
        for (const QAction* action : menu->actions()) {
            texts << (action->isSeparator() ? QStringLiteral("-") : action->text());
        }
        return texts;
    }
    // The items of the Bookmarks menu (M18), as it fills them when opened.
    static QMenu* OpenBookmarksMenu(MainWindow& window)
    {
        auto* menu = window.findChild<QMenu*>(QStringLiteral("menuBookmarks"));
        if (menu != nullptr) {
            emit menu->aboutToShow();
        }
        return menu;
    }
    static QStringList TextsOf(const QMenu* menu)
    {
        QStringList texts;
        for (const QAction* action : menu->actions()) {
            texts << (action->isSeparator() ? QStringLiteral("-") : action->text());
        }
        return texts;
    }
    // Triggers the item of the Reading History menu at row (from 0).
    static void TriggerHistoryItem(MainWindow& window, int row)
    {
        auto* menu = window.findChild<QMenu*>(QStringLiteral("menuHistory"));
        QVERIFY(menu != nullptr);
        emit menu->aboutToShow();
        QVERIFY(row < menu->actions().size());
        menu->actions().at(row)->trigger();
    }
    // Shows window with the item at row of 作品A (an image) in the preview
    // mode, entered with Return as the user does.
    void EnterPreviewAt(MainWindow& window, int row);
    // Shows window with the image at row of folder in the preview mode, and
    // waits until it is shown.
    void EnterPreviewIn(MainWindow& window, const QString& folder, int row);
    // Shows window with the image at row of folder in the reading mode (3),
    // and waits until its pages in view are shown.
    void EnterReadingIn(MainWindow& window, const QString& folder, int row);
    // Real images in folder (copies of the test set's png/rgb.png, 64 × 48):
    // pages that are shown, not failed.
    static void CreateImages(const QString& folder, const QStringList& names);
    // An animation (qt/animation.gif: five frames) as 001.gif and a still
    // image as 002.png, in folder.
    static void CreateAnimation(const QString& folder);
    // Upright images (30×40) of names in folder: the double page pairs them
    // (CreateImages()'s are wide, shown alone).
    static void CreateUprightImages(const QString& folder, const QStringList& names)
    {
        QVERIFY(QDir().mkpath(folder));
        QImage image(30, 40, QImage::Format_RGB32);
        image.fill(Qt::darkCyan);
        for (const QString& name : names) {
            QVERIFY(image.save(folder + u'/' + name, "PNG"));
        }
    }
    // Two large upright images (3000 × 4500, red) in folder: the preview
    // mode shows one whole, smaller than the reading mode (as wide as its
    // column), and scaling it again for the other mode takes a while.
    static void CreateLargeUprightImages(const QString& folder)
    {
        QVERIFY(QDir().mkpath(folder));
        QImage image(3000, 4500, QImage::Format_RGB32);
        image.fill(QColor(220, 40, 40));
        QVERIFY(image.save(folder + QStringLiteral("/001.jpg"), "JPEG"));
        QVERIFY(image.save(folder + QStringLiteral("/002.jpg"), "JPEG"));
    }
    static PreviewPanel* Preview(MainWindow& window) { return window.findChild<PreviewPanel*>(); }
    // The row of the bookmarks bar, below the toolbar (M18).
    static QToolBar* BookmarksToolBar(MainWindow& window)
    {
        return window.findChild<QToolBar*>(QStringLiteral("bookmarksToolBar"));
    }
    // The first button of the bookmarks bar.
    static QToolButton* FirstBookmarkButton(MainWindow& window)
    {
        return window.findChild<BookmarkBar*>()->findChild<QToolButton*>(
            QStringLiteral("bookmarkButton"));
    }
    // The star at the end of the location field (M18).
    static QAction* BookmarkStar(MainWindow& window)
    {
        return window.findChild<QAction*>(QStringLiteral("bookmarkStarAction"));
    }
    // The bubble of the bookmark just added or edited; closes it, as Done.
    static QString CloseBookmarkBubble(MainWindow& window)
    {
        QPointer<BookmarkBubble> bubble = window.findChild<BookmarkBubble*>();
        if (bubble.isNull() || !bubble->isVisible()) {
            return QString();
        }
        const QString title = bubble->findChild<QLabel*>(QStringLiteral("bookmarkTitle"))->text();
        bubble->close();
        if (!QTest::qWaitFor([&bubble] { return bubble.isNull(); })) {
            return QStringLiteral("(not closed)");
        }
        return title;
    }
    static ReadingPanel* Reading(MainWindow& window) { return window.findChild<ReadingPanel*>(); }
    static QToolButton* PageNumber(MainWindow& window)
    {
        return window.findChild<QToolButton*>(QStringLiteral("pageNumberButton"));
    }
    static PageSliderPreview* SliderThumbnails(MainWindow& window)
    {
        return window.findChild<PageSliderPreview*>();
    }
    // Presses the page slider by its right end: on the last page.
    static void PressSliderAtTheEnd(MainWindow& window)
    {
        QSlider* slider = Slider(window);
        QTest::mousePress(slider, Qt::LeftButton, Qt::NoModifier,
                          QPoint(slider->width() * 19 / 20, slider->height() / 2));
    }
    static QToolBar* ToolBar(MainWindow& window)
    {
        return window.findChild<QToolBar*>(QStringLiteral("navigationToolBar"));
    }
    // The mouse moved to pos in widget, from a point beside it: it moves even
    // where it is already (left there by a test before), which no event says.
    static void MoveMouseTo(QWidget* widget, QPoint pos)
    {
        QTest::mouseMove(widget, pos + QPoint(1, 1));
        QTest::mouseMove(widget, pos);
    }
    // The mouse moved to global (on the screen) while the menu is open, as on
    // Windows, where the menu takes the mouse: the move goes to the menu, the
    // window under it sees none (QTest::mouseMove() moves the cursor, and
    // the offscreen platform tells the window it left it for the menu).
    static void MoveMouseWhileMenuOpen(QMenu* menu, QPoint global)
    {
        QMouseEvent move(QEvent::MouseMove, menu->mapFromGlobal(global), global, Qt::NoButton,
                         Qt::NoButton, Qt::NoModifier);
        QCoreApplication::sendEvent(menu, &move);
    }
    // The top control bar is shown: the menu bar (unless it is the system's,
    // at the top of the screen on macOS) and the toolbar.
    static bool IsTopBarShown(MainWindow& window)
    {
        return ToolBar(window)->isVisible() &&
               (window.menuBar()->isNativeMenuBar() || window.menuBar()->isVisible());
    }
    // The bottom one: the page slider and the status bar.
    static bool IsBottomBarShown(MainWindow& window)
    {
        return window.findChild<QWidget*>(QStringLiteral("pageSliderBar"))->isVisible() &&
               window.statusBar()->isVisible();
    }
    // An image larger than the window, its rows in other colours: where it is
    // drawn shows in a grab of the window.
    static void CreateStripedImage(const QString& path)
    {
        QImage image(1200, 1800, QImage::Format_RGB32);
        for (int y = 0; y < image.height(); ++y) {
            const QRgb colour = QColor::fromHsv((y / 6) % 360, 200, 220).rgb();
            for (int x = 0; x < image.width(); ++x) {
                image.setPixel(x, y, colour);
            }
        }
        QVERIFY(image.save(path));
    }
    static QSlider* Slider(MainWindow& window)
    {
        return window.findChild<QSlider*>(QStringLiteral("pageSlider"));
    }
    // The left bar's icon bar, its panel and the button that opens it
    // (docs/milestones/M28.5-left-bar.md).
    static QWidget* IconBarOf(MainWindow& window)
    {
        return window.findChild<QWidget*>(QStringLiteral("iconBar"));
    }
    // Something besides the background drawn in area of the tree's viewport.
    static bool IsDrawnIn(QTreeView* tree, const QRect& area)
    {
        QWidget* viewport = tree->viewport();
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
    // The tree's items drawn (M28.5-11): its first rows, in its top quarter.
    static bool IsDrawn(QTreeView* tree)
    {
        const QRect rect = tree->viewport()->rect();
        return IsDrawnIn(tree, QRect(0, 0, rect.width(), rect.height() / 4));
    }
    // The folder tree drawn, not the loading look (M28.5-15: at least
    // FolderTreeView::kLeastLoadingMs once opened): input there goes to its
    // items, as a user's once they see them.
    static bool IsTreeDrawn(MainWindow& window)
    {
        return !window.findChild<FolderTreeView*>(QStringLiteral("folderTree"))->IsPaintHeld();
    }
    // The loading look drawn in its place (M28.5-15): in the tree's middle.
    static bool IsLoadingDrawn(QTreeView* tree)
    {
        const QRect rect = tree->viewport()->rect();
        return IsDrawnIn(tree, QRect(0, rect.height() * 3 / 8, rect.width(), rect.height() / 4));
    }
    static QWidget* PanelOf(MainWindow& window)
    {
        return window.findChild<QWidget*>(QStringLiteral("leftPanel"));
    }
    static QToolButton* FolderTreeButton(MainWindow& window)
    {
        return window.findChild<QToolButton*>(
            QStringLiteral("action_global_toggle_folder_treeButton"));
    }
    // Answers the next message box (a file operation's question): yes (its
    // accepting button) or no (cancel); its text once it was there.
    static std::shared_ptr<QString> AnswerNextMessageBox(bool yes)
    {
        auto text = std::make_shared<QString>();
        auto* timer = new QTimer;
        timer->setInterval(10);
        QObject::connect(timer, &QTimer::timeout, [timer, text, yes] {
            auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
            if (box == nullptr) {
                return;
            }
            timer->stop();
            timer->deleteLater();
            *text = box->text();
            const QMessageBox::ButtonRole wanted =
                yes ? QMessageBox::AcceptRole : QMessageBox::RejectRole;
            for (QAbstractButton* button : box->buttons()) {
                if (box->buttonRole(button) == wanted) {
                    button->click();
                    return;
                }
            }
        });
        timer->start();
        return text;
    }
    // The folder tree's current item: its path's host; empty without one.
    static QString TreeCurrent(MainWindow& window)
    {
        auto* tree = window.findChild<QTreeView*>(QStringLiteral("folderTree"));
        const std::optional<VfsPath> path =
            window.GetFolderTreeModel().PathOf(tree->currentIndex());
        return path ? path->host : QString();
    }
    // The hints at the bottom-right (docs/milestones/M9.5-keyboard.md, 提示),
    // the oldest first.
    static QStringList Toasts(MainWindow& window)
    {
        return window.findChild<ToastStack*>()->GetTexts();
    }
    // Lists folder (in the test data) and waits until it is shown.
    void NavigateAndWait(MainWindow& window, const QString& folder);
    QString Data(const QString& relative) const { return data_->path() + u'/' + relative; }
    // Opens the settings, does change() in the dialog, and closes it.
    static void ChangeSettings(MainWindow& window, const std::function<void(QWidget&)>& change)
    {
        bool found = false;
        QTimer::singleShot(0, &window, [&found, &change] {
            QPointer<QWidget> dialog = QApplication::activeModalWidget();
            found = dialog != nullptr;
            if (dialog) {
                change(*dialog);
                dialog->close();
            }
        });
        Action(window, "action_global_settings")->trigger();  // returns when closed
        QVERIFY(found);
    }
    static QAction* Action(MainWindow& window, const char* name)
    {
        return window.findChild<QAction*>(QLatin1String(name));
    }
    // A toolbar button's tooltip (M26): name and the key, as the menus show
    // it.
    static QString NameAndKey(const QString& name, const char* key)
    {
        return QStringLiteral("%1 (%2)").arg(
            name, QKeySequence::fromString(QLatin1String(key), QKeySequence::PortableText)
                      .toString(QKeySequence::NativeText));
    }
    // The items the toolbar shows: actions by their object names, widgets by
    // theirs.
    static QStringList ShownToolBarItems(MainWindow& window)
    {
        auto* toolbar = window.findChild<QToolBar*>(QStringLiteral("navigationToolBar"));
        QStringList names;
        for (QAction* action : toolbar->actions()) {
            if (action->isSeparator() || !action->isVisible()) {
                continue;
            }
            names << (action->objectName().isEmpty()
                          ? toolbar->widgetForAction(action)->objectName()
                          : action->objectName());
        }
        return names;
    }
    static QMenu* Menu(MainWindow& window, const char* name)
    {
        return window.findChild<QMenu*>(QLatin1String(name));
    }
    // The items menu shows, by their object names; a submenu by its own.
    static QStringList ShownItems(const QMenu* menu)
    {
        QStringList names;
        for (const QAction* action : menu->actions()) {
            if (action->isSeparator() || !action->isVisible()) {
                continue;
            }
            names << (action->menu() != nullptr ? action->menu()->objectName()
                                                : action->objectName());
        }
        return names;
    }
    // As ShownItems(), with "|" for each separator.
    static QStringList ShownItemsAndSeparators(const QMenu* menu)
    {
        QStringList names;
        for (const QAction* action : menu->actions()) {
            if (!action->isVisible()) {
                continue;
            }
            if (action->isSeparator()) {
                names << QStringLiteral("|");
            } else {
                names << (action->menu() != nullptr ? action->menu()->objectName()
                                                    : action->objectName());
            }
        }
        return names;
    }
    // The items as the menu shows them (docs/milestones/
    // M32.5-interface-structure.md, 工作項目 3): "|" between groups only;
    // QMenu leaves out the separators at its ends and those in a row.
    static QStringList DisplayedItems(const QMenu* menu)
    {
        QStringList names;
        for (const QString& name : ShownItemsAndSeparators(menu)) {
            if (name == QLatin1String("|") &&
                (names.isEmpty() || names.last() == QLatin1String("|"))) {
                continue;
            }
            names << name;
        }
        if (!names.isEmpty() && names.last() == QLatin1String("|")) {
            names.removeLast();
        }
        return names;
    }
    // The item of menu, or of a submenu of it, called name; null if none.
    static QAction* ItemOf(const QMenu* menu, const QString& name)
    {
        for (QAction* action : menu->actions()) {
            if (action->objectName() == name) {
                return action;
            }
            if (action->menu() != nullptr) {
                if (QAction* found = ItemOf(action->menu(), name)) {
                    return found;
                }
            }
        }
        return nullptr;
    }
    // The settings file as saved, read again.
    std::unique_ptr<Settings> SavedSettings() const
    {
        auto saved = std::make_unique<Settings>(paths_.GetSettingsFile());
        saved->Load();
        return saved;
    }
    // Opens paths in window and waits until the items are shown.
    static void OpenAndWait(MainWindow& window, const QStringList& paths)
    {
        QSignalSpy ready(&window.GetNavigator(), &ContentNavigator::ItemsReady);
        window.OpenPaths(paths);
        QVERIFY(ready.wait());
    }
    // The title of the error in place of the thumbnails (a location that
    // cannot be opened, M17-01); empty when none is shown.
    static QString ErrorTitle(MainWindow& window)
    {
        const auto* title =
            window.findChild<ThumbnailPanel*>()->findChild<QLabel*>(QStringLiteral("errorTitle"));
        return title != nullptr && title->isVisible() ? title->text() : QString();
    }
    static bool IsShowingList(MainWindow& window) { return List(window)->isVisible(); }
    // Neither the preview nor the reading mode.
    static bool IsThumbnailMode(const MainWindow& window)
    {
        return !window.IsPreviewMode() && !window.IsReadingMode();
    }
    // The letters that menu (and its submenus) has twice among the items it
    // shows, added to out as "where: item, item" (R3-U01, M31.5).
    static void AddRepeatedLetters(QMenu* menu, const QString& where, QStringList* out)
    {
        emit menu->aboutToShow();  // the items made then (History, Bookmarks)
        QHash<QChar, QString> letters;
        for (QAction* action : menu->actions()) {
            if (action->isSeparator() || !action->isVisible()) {
                continue;
            }
            const QChar letter = MnemonicOf(action->text());
            if (!letter.isNull()) {
                if (letters.contains(letter)) {
                    *out << QStringLiteral("%1: %2 / %3")
                                .arg(where, letters.value(letter), action->text());
                } else {
                    letters.insert(letter, action->text());
                }
            }
            if (action->menu() != nullptr) {
                AddRepeatedLetters(action->menu(), where + u" > " + action->text(), out);
            }
        }
    }
    // The letter after the "&" of a text, in upper case; none without one.
    static QChar MnemonicOf(const QString& text)
    {
        for (qsizetype i = 0; i + 1 < text.size(); ++i) {
            if (text[i] == u'&') {
                if (text[i + 1] != u'&') {
                    return text[i + 1].toUpper();
                }
                ++i;  // "&&": an ampersand
            }
        }
        return {};
    }
    static QListView* List(MainWindow& window)
    {
        return window.findChild<QListView*>(QStringLiteral("thumbnailList"));
    }
    static ThumbnailPanel* Thumbnails(MainWindow& window)
    {
        return window.findChild<ThumbnailPanel*>();
    }
    // The thumbnail called name made the current one.
    static void MakeCurrent(MainWindow& window, const QString& name)
    {
        QListView* list = List(window);
        for (int row = 0; row < list->model()->rowCount(); ++row) {
            const QModelIndex index = list->model()->index(row, 0);
            if (index.data().toString() == name) {
                list->setCurrentIndex(index);
                return;
            }
        }
        QFAIL(qPrintable(name));
    }
    // Keyboard shortcuts need the window shown and active, with the focus in
    // the view, as when the program runs.
    static void ShowWithFocusInList(MainWindow& window)
    {
        window.show();
        QVERIFY(QTest::qWaitForWindowActive(&window));
        List(window)->setFocus();
    }

    std::unique_ptr<QTemporaryDir> dir_;
    std::unique_ptr<QTemporaryDir> data_;
    AppPaths paths_;
    std::unique_ptr<Settings> settings_;
};

namespace {

void CreateFile(const QString& path, qint64 size = 1)
{
    QFile file(path);
    QVERIFY2(file.open(QIODevice::WriteOnly), qPrintable(path));
    file.write(QByteArray(size, 'x'));
}

// A hidden image made in folder, its path, named to be the first page: on
// Windows hidden by its attribute; elsewhere by its name, starting with '.'.
QString MakeHiddenImage(const QString& folder)
{
#ifdef Q_OS_WIN
    const QString path = folder + QStringLiteral("/000.jpg");
    CreateFile(path);
    constexpr unsigned long kHidden = 0x2;  // FILE_ATTRIBUTE_HIDDEN
    SetFileAttributesW(reinterpret_cast<const wchar_t*>(QDir::toNativeSeparators(path).utf16()),
                       kHidden);
#else
    const QString path = folder + QStringLiteral("/.000.jpg");
    CreateFile(path);
#endif
    return path;
}

// "表紙.jpg" in Shift-JIS, without ZIP's UTF-8 flag: its encoding is detected.
const QByteArray kShiftJisCover("\x95\x5C\x8E\x86\x2E\x6A\x70\x67");

// A ZIP archive at path, its folder made if needed.
void CreateZip(const QString& path, const QList<test::ZipEntry>& entries)
{
    QVERIFY(QDir().mkpath(QFileInfo(path).path()));
    QFile file(path);
    QVERIFY2(file.open(QIODevice::WriteOnly), qPrintable(path));
    file.write(test::WriteZip(entries));
}

}  // namespace

void TestMainWindow::init()
{
    // The machine's memory unseen: plenty of room (M19 code review: with
    // less than 512 MiB free the caches let go in the middle of a test).
    MemoryWatch::SetProgramQueryForTesting(
        [] { return SystemMemory::State{qint64(64) << 30, false}; });
    // A portable installation in a temporary folder.
    dir_ = std::make_unique<QTemporaryDir>();
    QVERIFY(dir_->isValid());
    QFile marker(dir_->filePath(QStringLiteral("portable.ini")));
    QVERIFY(marker.open(QIODevice::WriteOnly));
    marker.close();
    paths_ = AppPaths::Resolve(dir_->path());
    settings_ = std::make_unique<Settings>(paths_.GetSettingsFile());
    settings_->Load();
    // The tests' system speaks Traditional Chinese, whatever the machine's
    // (a new settings file's language is the system's, M33).
    SetSystemLanguagesForTesting(QStringList{QStringLiteral("zh-TW")});
    // Folders opened in the thumbnails, as the tests of the thumbnail mode
    // take them; those of opening folders set the mode (M14-07).
    settings_->SetOpenFolderMode(ViewMode::Thumbnail);

    // Test data: a folder, an archive, two images and another file.
    data_ = std::make_unique<QTemporaryDir>();
    QVERIFY(data_->isValid());
    QVERIFY(QDir(data_->path()).mkpath(QStringLiteral("作品A/第1話")));
    CreateFile(Data(QStringLiteral("作品A/第2卷.zip")), 300);
    CreateFile(Data(QStringLiteral("作品A/001.jpg")), 2048);
    CreateFile(Data(QStringLiteral("作品A/002.jpg")), 100);
    CreateFile(Data(QStringLiteral("作品A/notes.txt")), 10);
    CreateFile(Data(QStringLiteral("作品A/第1話/001.jpg")));
}

void TestMainWindow::NavigateAndWait(MainWindow& window, const QString& folder)
{
    QSignalSpy ready(&window.GetNavigator(), &ContentNavigator::ItemsReady);
    window.GetNavigator().Navigate(VfsPath{folder, QString()});
    QVERIFY(ready.wait());
}

void TestMainWindow::construct_default_hasMenusToolBarViewsAndStatusBar()
{
    MainWindow window(*settings_, paths_);
    QCOMPARE(window.windowTitle(), QStringLiteral("Tsuzuku"));
    for (const char* name : {"menuFile", "menuView", "menuGo", "menuHelp"}) {
        QVERIFY2(window.findChild<QMenu*>(QLatin1String(name)) != nullptr, name);
    }
    for (const char* name :
         {"action_global_quit", "action_global_go_back", "action_global_go_forward",
          "action_global_go_up", "action_global_refresh", "actionSortByName",
          "actionSortByModified", "actionSortBySize", "actionSortDescending",
          "actionSortNumbersByValue", "actionOpenLogFolder", "actionAbout"}) {
        QVERIFY2(Action(window, name) != nullptr, name);
    }
    QVERIFY(window.findChild<QToolBar*>(QStringLiteral("navigationToolBar")) != nullptr);
    QVERIFY(window.findChild<QLineEdit*>(QStringLiteral("locationEdit")) != nullptr);
    QVERIFY(window.findChild<QStackedWidget*>(QStringLiteral("views")) != nullptr);
    QVERIFY(window.findChild<ThumbnailPanel*>() != nullptr);
    QVERIFY(window.statusBar() != nullptr);
}

void TestMainWindow::statusBar_default_hasNoSizeGrip()
{
    // As in VS Code; the window is resized from its edges.
    MainWindow window(*settings_, paths_);
    QVERIFY(!window.statusBar()->isSizeGripEnabled());
}

void TestMainWindow::toolBar_navigationActions_useTheThemedIcons()
{
    MainWindow window(*settings_, paths_);
    QCOMPARE(Action(window, "action_global_go_back")->icon().name(), QStringLiteral("back"));
    QCOMPARE(Action(window, "action_global_go_forward")->icon().name(), QStringLiteral("forward"));
    QCOMPARE(Action(window, "action_global_go_up")->icon().name(), QStringLiteral("up"));
    QCOMPARE(Action(window, "action_global_refresh")->icon().name(), QStringLiteral("refresh"));
}

void TestMainWindow::toolBar_contextMenu_offersNoWayToHideIt()
{
    // The control bars are shown and hidden as the settings say
    // (docs/milestones/M7-preview-mode.md, 控制列的隱藏): no menu of Qt's
    // hides the toolbar, which they would show again.
    MainWindow window(*settings_, paths_);
    const std::unique_ptr<QMenu> menu(window.createPopupMenu());
    QVERIFY(menu == nullptr);
}

void TestMainWindow::toolBar_viewingButtons_followTheMode()
{
    // docs/milestones/M7-preview-mode.md, 圖 1 (方案 B): after the location,
    // the display mode (the preview mode's only), zoom out, zoom in and full
    // screen. The modes' buttons at the end, after full screen, since M32.5
    // (docs/milestones/M32.5-interface-structure.md, 實作時的決定 2, M32.5-01).
    MainWindow window(*settings_, paths_);
    QCOMPARE(
        ShownToolBarItems(window),
        (QStringList{"action_global_go_back", "action_global_go_forward", "action_global_go_up",
                     "action_global_refresh", "locationEdit", "actionZoomOut", "actionZoomIn",
                     "action_global_toggle_fullscreen", "action_global_toggle_thumbnail_mode",
                     "action_global_toggle_preview_mode", "action_global_toggle_reading_mode"}));
    QCOMPARE(Action(window, "action_global_toggle_thumbnail_mode")->icon().name(),
             QStringLiteral("thumbnail-mode"));
    QCOMPARE(Action(window, "action_global_toggle_preview_mode")->icon().name(),
             QStringLiteral("preview-mode"));
    QCOMPARE(Action(window, "action_global_toggle_reading_mode")->icon().name(),
             QStringLiteral("reading-mode"));
    QCOMPARE(Action(window, "actionZoomOut")->icon().name(), QStringLiteral("zoom-out"));
    QCOMPARE(Action(window, "actionZoomIn")->icon().name(), QStringLiteral("zoom-in"));
    QCOMPARE(Action(window, "action_global_toggle_fullscreen")->icon().name(),
             QStringLiteral("full-screen"));
    EnterPreviewAt(window, 2);
    QCOMPARE(
        ShownToolBarItems(window),
        (QStringList{"action_global_go_back", "action_global_go_forward", "action_global_go_up",
                     "action_global_refresh", "locationEdit", "displayModeButton", "actionZoomOut",
                     "actionZoomIn", "action_global_toggle_fullscreen",
                     "action_global_toggle_thumbnail_mode", "action_global_toggle_preview_mode",
                     "action_global_toggle_reading_mode"}));
    // The keys stay with the page.
    QCOMPARE(window.findChild<QToolButton*>(QStringLiteral("displayModeButton"))->focusPolicy(),
             Qt::NoFocus);
}

void TestMainWindow::toolBar_modeButtons_theModeShownPressed()
{
    // docs/milestones/M32.5-interface-structure.md, 實作時的決定 2 (R2-U04):
    // a button for each mode, the mode shown pressed; they switch the modes
    // as 1, 2 and 3 do. The keys stay with the page.
    CreateImages(Data(QStringLiteral("卷1")),
                 {QStringLiteral("001.png"), QStringLiteral("002.png")});
    MainWindow window(*settings_, paths_);
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    NavigateAndWait(window, Data(QStringLiteral("卷1")));
    auto* toolbar = window.findChild<QToolBar*>(QStringLiteral("navigationToolBar"));
    QVERIFY(toolbar != nullptr);
    const auto button = [&window, toolbar](const char* name) {
        return qobject_cast<QToolButton*>(toolbar->widgetForAction(Action(window, name)));
    };
    QToolButton* thumbnails = button("action_global_toggle_thumbnail_mode");
    QToolButton* preview = button("action_global_toggle_preview_mode");
    QToolButton* reading = button("action_global_toggle_reading_mode");
    QVERIFY(thumbnails != nullptr && preview != nullptr && reading != nullptr);
    const auto pressed = [thumbnails, preview, reading] {
        return QList<bool>{thumbnails->isChecked(), preview->isChecked(), reading->isChecked()};
    };
    if (!IsThumbnailMode(window)) {
        thumbnails->click();
    }
    QVERIFY(IsThumbnailMode(window));
    QCOMPARE(pressed(), (QList<bool>{true, false, false}));
    preview->click();
    QTRY_VERIFY(window.IsPreviewMode());
    QCOMPARE(pressed(), (QList<bool>{false, true, false}));
    reading->click();
    QTRY_VERIFY(window.IsReadingMode());
    QCOMPARE(pressed(), (QList<bool>{false, false, true}));
    thumbnails->click();
    QTRY_VERIFY(IsThumbnailMode(window));
    QCOMPARE(pressed(), (QList<bool>{true, false, false}));
    for (const QToolButton* each : {thumbnails, preview, reading}) {
        QCOMPARE(each->focusPolicy(), Qt::NoFocus);
    }
}

void TestMainWindow::toolBar_modeButtons_modeSwitched_stayInPlace()
{
    // docs/milestones/M32.5-interface-structure.md, M32.5-01: the modes'
    // buttons at the right end, after full screen with a separator before
    // them, so that switching the modes (the display mode and the page width
    // buttons come and go before them) leaves them where they are.
    CreateImages(Data(QStringLiteral("卷1")),
                 {QStringLiteral("001.png"), QStringLiteral("002.png")});
    MainWindow window(*settings_, paths_);
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    NavigateAndWait(window, Data(QStringLiteral("卷1")));
    auto* toolbar = window.findChild<QToolBar*>(QStringLiteral("navigationToolBar"));
    QVERIFY(toolbar != nullptr);
    const QList<QAction*> actions = toolbar->actions();
    QVERIFY(actions.size() >= 5);
    QCOMPARE(actions.mid(actions.size() - 3),
             (QList<QAction*>{Action(window, "action_global_toggle_thumbnail_mode"),
                              Action(window, "action_global_toggle_preview_mode"),
                              Action(window, "action_global_toggle_reading_mode")}));
    QVERIFY(actions.at(actions.size() - 4)->isSeparator());
    QCOMPARE(actions.at(actions.size() - 5), Action(window, "action_global_toggle_fullscreen"));
    // Each button's distance from the toolbar's right edge; -1 when it is
    // not on the toolbar (in its extension).
    const auto gaps = [&window, toolbar] {
        QCoreApplication::sendPostedEvents(nullptr, QEvent::LayoutRequest);
        QList<int> gaps;
        for (const char* name :
             {"action_global_toggle_thumbnail_mode", "action_global_toggle_preview_mode",
              "action_global_toggle_reading_mode"}) {
            const QWidget* button = toolbar->widgetForAction(Action(window, name));
            gaps << (button != nullptr && button->isVisible()
                         ? toolbar->width() - button->geometry().right()
                         : -1);
        }
        return gaps;
    };
    const auto* display_mode = window.findChild<QToolButton*>(QStringLiteral("displayModeButton"));
    const auto* page_width = window.findChild<QToolButton*>(QStringLiteral("pageWidthButton"));
    QVERIFY(display_mode != nullptr && page_width != nullptr);
    if (!IsThumbnailMode(window)) {
        Action(window, "action_global_toggle_thumbnail_mode")->trigger();
    }
    QTRY_VERIFY(IsThumbnailMode(window));
    const QList<int> in_thumbnails = gaps();
    QVERIFY2(!in_thumbnails.contains(-1), "a mode's button not on the toolbar");
    Action(window, "action_global_toggle_preview_mode")->trigger();
    QTRY_VERIFY(window.IsPreviewMode());
    QTRY_VERIFY(display_mode->isVisible());
    QCOMPARE(gaps(), in_thumbnails);
    Action(window, "action_global_toggle_reading_mode")->trigger();
    QTRY_VERIFY(window.IsReadingMode());
    QTRY_VERIFY(page_width->isVisible());
    QCOMPARE(gaps(), in_thumbnails);
    Action(window, "action_global_toggle_thumbnail_mode")->trigger();
    QTRY_VERIFY(IsThumbnailMode(window));
    QTRY_VERIFY(!page_width->isVisible());
    QCOMPARE(gaps(), in_thumbnails);
}

void TestMainWindow::toolBar_tooltips_theNamesWithTheirFirstKeys()
{
    // docs/milestones/M26-shortcuts-and-mouse.md, 設計重點 8: full screen's
    // F11, the first of F11 and Alt+Enter; the zoom buttons the thumbnail
    // mode's, the mode shown.
    MainWindow window(*settings_, paths_);
    QCOMPARE(Action(window, "action_global_go_back")->toolTip(),
             NameAndKey(QStringLiteral("Back"), "Alt+Left"));
    QCOMPARE(Action(window, "action_global_go_forward")->toolTip(),
             NameAndKey(QStringLiteral("Forward"), "Alt+Right"));
    QCOMPARE(Action(window, "action_global_go_up")->toolTip(),
             NameAndKey(QStringLiteral("Up"), "Backspace"));
    QCOMPARE(Action(window, "action_global_refresh")->toolTip(),
             NameAndKey(QStringLiteral("Refresh"), "F5"));
    QCOMPARE(Action(window, "actionZoomOut")->toolTip(),
             NameAndKey(QStringLiteral("Smaller Thumbnails"), "Ctrl+-"));
    QCOMPARE(Action(window, "actionZoomIn")->toolTip(),
             NameAndKey(QStringLiteral("Larger Thumbnails"), "Ctrl+="));
    QCOMPARE(Action(window, "action_global_toggle_fullscreen")->toolTip(),
             NameAndKey(QStringLiteral("Full Screen"), "F11"));
    // The modes' buttons (M32.5, 實作時的決定 2, R2-U05): their names and keys,
    // and a line of what each is, the user guide's words.
    QCOMPARE(Action(window, "action_global_toggle_thumbnail_mode")->toolTip(),
             NameAndKey(QStringLiteral("Thumbnail Mode"), "1") +
                 QStringLiteral("\nBrowse as in a file manager"));
    QCOMPARE(Action(window, "action_global_toggle_preview_mode")->toolTip(),
             NameAndKey(QStringLiteral("Preview Mode"), "2") +
                 QStringLiteral("\nOne page, or two side by side, at a time"));
    QCOMPARE(Action(window, "action_global_toggle_reading_mode")->toolTip(),
             NameAndKey(QStringLiteral("Reading Mode"), "3") +
                 QStringLiteral("\nAll the pages, one below the other, for webtoons"));
    // The drop-down buttons: their names only.
    QCOMPARE(window.findChild<QToolButton*>(QStringLiteral("displayModeButton"))->toolTip(),
             QStringLiteral("Display Mode"));
    QCOMPARE(window.findChild<QToolButton*>(QStringLiteral("pageWidthButton"))->toolTip(),
             QStringLiteral("Page Width"));
    QCOMPARE(window.findChild<QToolButton*>(QStringLiteral("animationSpeedButton"))->toolTip(),
             QStringLiteral("Playback Speed"));
}

void TestMainWindow::toolBar_tooltips_shortcutChanged_sayTheNewFirstKey()
{
    MainWindow window(*settings_, paths_);
    KeyboardShortcutManager& shortcuts = window.GetShortcuts();
    const QAction* back = Action(window, "action_global_go_back");
    QVERIFY(shortcuts.SetShortcuts(
        KeyContext::Global, KeyAction::GoBack,
        {QKeySequence(QStringLiteral("Ctrl+J")), QKeySequence(QStringLiteral("Ctrl+K"))}));
    QCOMPARE(back->toolTip(), NameAndKey(QStringLiteral("Back"), "Ctrl+J"));
    QVERIFY(shortcuts.SetShortcuts(KeyContext::Global, KeyAction::GoBack, {}));
    QCOMPARE(back->toolTip(), QStringLiteral("Back"));  // without keys, the name
    // The zoom buttons, in the thumbnail mode: the keys of zooming, global
    // since M26.5, named as the thumbnail mode's.
    const QAction* zoom_in = Action(window, "actionZoomIn");
    QVERIFY(shortcuts.SetShortcuts(KeyContext::Global, KeyAction::ZoomIn,
                                   {QKeySequence(QStringLiteral("Ctrl+Shift+F9"))}));
    QCOMPARE(zoom_in->toolTip(), NameAndKey(QStringLiteral("Larger Thumbnails"), "Ctrl+Shift+F9"));
    // All restored at once.
    shortcuts.ResetToDefaults();
    QCOMPARE(back->toolTip(), NameAndKey(QStringLiteral("Back"), "Alt+Left"));
    QCOMPARE(zoom_in->toolTip(), NameAndKey(QStringLiteral("Larger Thumbnails"), "Ctrl+="));
}

void TestMainWindow::toolBar_zoomTooltips_followTheMode()
{
    // The names of the mode shown: the buttons do what they do there. The
    // keys global since M26.5 (設計重點 5), the same in the three.
    MainWindow window(*settings_, paths_);
    KeyboardShortcutManager& shortcuts = window.GetShortcuts();
    QVERIFY(shortcuts.SetShortcuts(KeyContext::Global, KeyAction::ZoomOut,
                                   {QKeySequence(QStringLiteral("Ctrl+Shift+F7"))}));
    const QAction* zoom_out = Action(window, "actionZoomOut");
    const QAction* zoom_in = Action(window, "actionZoomIn");
    QCOMPARE(zoom_out->toolTip(),
             NameAndKey(QStringLiteral("Smaller Thumbnails"), "Ctrl+Shift+F7"));
    EnterPreviewAt(window, 2);
    QCOMPARE(zoom_out->toolTip(), NameAndKey(QStringLiteral("Zoom Out"), "Ctrl+Shift+F7"));
    QCOMPARE(zoom_in->toolTip(), NameAndKey(QStringLiteral("Zoom In"), "Ctrl+="));
    Action(window, "action_global_toggle_reading_mode")->trigger();
    QTRY_VERIFY(window.IsReadingMode());
    QCOMPARE(zoom_out->toolTip(), NameAndKey(QStringLiteral("Zoom Out"), "Ctrl+Shift+F7"));
    QCOMPARE(zoom_in->toolTip(), NameAndKey(QStringLiteral("Zoom In"), "Ctrl+="));
    // A key changed in a mode shown.
    QVERIFY(shortcuts.SetShortcuts(KeyContext::Global, KeyAction::ZoomIn,
                                   {QKeySequence(QStringLiteral("Ctrl+Shift+F10"))}));
    QCOMPARE(zoom_in->toolTip(), NameAndKey(QStringLiteral("Zoom In"), "Ctrl+Shift+F10"));
    Action(window, "action_global_toggle_thumbnail_mode")->trigger();
    QTRY_VERIFY(!window.IsPreviewMode() && !window.IsReadingMode());
    QCOMPARE(zoom_out->toolTip(),
             NameAndKey(QStringLiteral("Smaller Thumbnails"), "Ctrl+Shift+F7"));
    QCOMPARE(zoom_in->toolTip(), NameAndKey(QStringLiteral("Larger Thumbnails"), "Ctrl+Shift+F10"));
}

void TestMainWindow::toolBar_zoomInTheThumbnailMode_changesTheThumbnailSize()
{
    // As Ctrl+= and Ctrl+- there.
    MainWindow window(*settings_, paths_);
    NavigateAndWait(window, Data(QStringLiteral("作品A")));
    const ThumbnailPanel* panel = window.findChild<ThumbnailPanel*>();
    const int size = panel->GetThumbnailSize();
    Action(window, "actionZoomIn")->trigger();
    QVERIFY(panel->GetThumbnailSize() > size);
    Action(window, "actionZoomOut")->trigger();
    QCOMPARE(panel->GetThumbnailSize(), size);
    Action(window, "actionZoomOut")->trigger();
    QVERIFY(panel->GetThumbnailSize() < size);
}

void TestMainWindow::toolBar_zoomInThePreviewMode_zoomsThePage()
{
    // A page larger than the window: fitted, it is shown smaller.
    const QString album = Data(QStringLiteral("大圖"));
    QVERIFY(QDir().mkpath(album));
    QImage image(1200, 1800, QImage::Format_RGB32);
    image.fill(Qt::gray);
    QVERIFY(image.save(album + QStringLiteral("/001.png")));
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    EnterPreviewIn(window, album, 0);
    const int thumbnail_size = window.findChild<ThumbnailPanel*>()->GetThumbnailSize();
    const double scale = Preview(window)->GetGeometry().GetScale();
    Action(window, "actionZoomIn")->trigger();
    QVERIFY(Preview(window)->GetGeometry().IsZoomedManually());
    QVERIFY(Preview(window)->GetGeometry().GetScale() > scale);
    Action(window, "actionZoomOut")->trigger();
    Action(window, "actionZoomOut")->trigger();
    QVERIFY(Preview(window)->GetGeometry().GetScale() < scale);
    QCOMPARE(window.findChild<ThumbnailPanel*>()->GetThumbnailSize(), thumbnail_size);
}

void TestMainWindow::toolBar_displayModeButton_showsAndSetsTheMode()
{
    MainWindow window(*settings_, paths_);
    EnterPreviewAt(window, 2);
    auto* button = window.findChild<QToolButton*>(QStringLiteral("displayModeButton"));
    QCOMPARE(button->text(), QStringLiteral("Fit Window"));
    QCOMPARE(button->popupMode(), QToolButton::InstantPopup);
    // As the View menu's (M13, docs/milestones/M13-double-page.md, 圖 5).
    QCOMPARE(button->menu()->actions(),
             window.findChild<QMenu*>(QStringLiteral("menuDisplayMode"))->actions());
    button->menu()->actions().at(1)->trigger();
    QCOMPARE(Preview(window)->GetDisplayMode(), DisplayMode::FitWidth);
    QCOMPARE(button->text(), QStringLiteral("Fit Width"));
    QTest::keyClick(Preview(window), Qt::Key_M);  // the next one
    QCOMPARE(button->text(), QStringLiteral("Fit Height"));
}

void TestMainWindow::statusBar_fontSizes_errorIconAsTheToolBars()
{
    // The number of errors in the status bar: its icon as large as the
    // toolbar's for the font, as the bookmark bar's and the search bar's
    // (M18.5-01: 16 beside a large font).
    MainWindow window(*settings_, paths_);
    const auto* toolbar = window.findChild<QToolBar*>(QStringLiteral("navigationToolBar"));
    const auto* errors = window.findChild<QToolButton*>(QStringLiteral("errorCountButton"));
    QVERIFY(toolbar != nullptr && errors != nullptr);
    QFont font = window.font();
    for (const int points : {9, 24, 40}) {
        font.setPointSize(points);
        window.setFont(font);
        QVERIFY2(errors->iconSize() == toolbar->iconSize(),
                 qPrintable(QStringLiteral("%1 pt: %2, the toolbar's %3")
                                .arg(points)
                                .arg(errors->iconSize().height())
                                .arg(toolbar->iconSize().height())));
    }
}

void TestMainWindow::toolBar_fontSizes_growTheIconsInStepsOfEight()
{
    MainWindow window(*settings_, paths_);
    auto* toolbar = window.findChild<QToolBar*>(QStringLiteral("navigationToolBar"));
    QFont font = window.font();
    int smallest = 0;
    int largest = 0;
    for (int points = 6; points <= 40; points += 2) {
        font.setPointSize(points);
        window.setFont(font);
        const int line = QFontMetrics(font).height();
        const int size = toolbar->iconSize().height();
        const QString message =
            QStringLiteral("%1 pt: icon %2, line %3").arg(points).arg(size).arg(line);
        // Steps of 8 pixels, so that the 1-pixel lines of the icons keep their
        // places on the pixel grid: VS Code's 16 with the usual fonts, never
        // less, otherwise the largest step that fits in a line of the font.
        QVERIFY2(size >= 16 && size % 8 == 0, qPrintable(message));
        QVERIFY2(size == 16 || (size <= line && size > line - 8), qPrintable(message));
        QCOMPARE(toolbar->iconSize().width(), size);
        smallest = smallest == 0 ? size : std::min(smallest, size);
        largest = std::max(largest, size);
    }
    QVERIFY(largest > smallest);
}

void TestMainWindow::close_savesWindowGeometry()
{
    {
        MainWindow window(*settings_, paths_);
        window.show();
        window.resize(640, 480);
        window.close();
    }
    QVERIFY(!settings_->GetWindowGeometry().isEmpty());

    Settings reloaded(paths_.GetSettingsFile());
    QVERIFY(reloaded.Load().file_existed);
    QCOMPARE(reloaded.GetWindowGeometry(), settings_->GetWindowGeometry());
}

void TestMainWindow::exitKeys_altF4OrCtrlQ_closeTheWindowAndSave_data()
{
    QTest::addColumn<QKeySequence>("key");
    QTest::newRow("Alt+F4") << QKeySequence(Qt::ALT | Qt::Key_F4);
    QTest::newRow("Ctrl+Q") << QKeySequence(Qt::CTRL | Qt::Key_Q);
}

void TestMainWindow::exitKeys_altF4OrCtrlQ_closeTheWindowAndSave()
{
    // M26.5 (設計重點 1.4): Exit by Alt+F4 too, the key the File menu shows;
    // the window closes and saves its settings as by Ctrl+Q. (On Windows,
    // Qt leaves Alt+F4 to the system, which closes the window the same way:
    // the node's 實作時的決定.)
    QFETCH(QKeySequence, key);
    const QString folder = Data(QStringLiteral("作品A"));
    {
        MainWindow window(*settings_, paths_);
        NavigateAndWait(window, folder);
        ShowWithFocusInList(window);
        QCOMPARE(Action(window, "action_global_quit")->shortcut(),
                 QKeySequence(Qt::ALT | Qt::Key_F4));
        QTest::keyClick(QApplication::focusWidget(), key[0].key(), key[0].keyboardModifiers());
        QTRY_VERIFY(!window.isVisible());
    }
    QVERIFY(!settings_->GetWindowGeometry().isEmpty());
    QCOMPARE(settings_->GetLastLocation().host, folder);
    Settings reloaded(paths_.GetSettingsFile());
    QVERIFY(reloaded.Load().file_existed);
    QCOMPARE(reloaded.GetWindowGeometry(), settings_->GetWindowGeometry());
    QCOMPARE(reloaded.GetLastLocation().host, folder);
}

void TestMainWindow::shortcuts_earlierVersion_convertedOnceAndSaved()
{
    // M26.5 (設計重點 4.1): the shortcuts of 1.1.0 converted when read, and
    // saved as this version's, with its version. Read again, not converted
    // again: → would no longer turn the page (設計重點 4.3).
    settings_->SetKeyboardShortcuts(QJsonDocument::fromJson(R"({
        "preview_mode": {"next_image": ["Right", "N"], "zoom_in": ["Ctrl+=", "Z"]}
    })")
                                        .object());
    const QJsonObject converted = QJsonDocument::fromJson(R"({
        "version": 3,
        "global": {"zoom_in": ["Ctrl+=", "Z"]},
        "preview_mode": {"next_image": "N"}
    })")
                                      .object();
    {
        MainWindow window(*settings_, paths_);
        QCOMPARE(settings_->GetKeyboardShortcuts(), converted);
        QCOMPARE(Action(window, "action_preview_mode_zoom_in")->shortcuts().value(1),
                 QKeySequence(Qt::Key_Z));
        QCOMPARE(Action(window, "action_preview_mode_turn_page_right")->shortcut(),
                 QKeySequence(Qt::Key_Right));
        window.show();
        window.close();
    }
    const std::unique_ptr<Settings> saved = SavedSettings();
    QCOMPARE(saved->GetKeyboardShortcuts(), converted);
    MainWindow again(*saved, paths_);
    QCOMPARE(saved->GetKeyboardShortcuts(), converted);
    QCOMPARE(Action(again, "action_preview_mode_turn_page_right")->shortcut(),
             QKeySequence(Qt::Key_Right));
    QCOMPARE(Action(again, "action_preview_mode_next_image")->shortcut(), QKeySequence(Qt::Key_N));
}

void TestMainWindow::construct_restoresSavedGeometry()
{
    {
        MainWindow window(*settings_, paths_);
        window.show();
        window.resize(640, 480);
        window.close();
    }
    MainWindow window(*settings_, paths_);
    QCOMPARE(window.size(), QSize(640, 480));
}

void TestMainWindow::settingsResetNotice_showsBackupFileName()
{
    // A toast that waits to be read (docs/milestones/M9.5-keyboard.md, 提示):
    // the location opened after it does not take it away; a click does.
    MainWindow window(*settings_, paths_);
    window.ShowSettingsResetNotice(QStringLiteral("C:/data/settings.json.bad-20261113-101010"));
    NavigateAndWait(window, Data(QStringLiteral("作品A")));
    QCOMPARE(Toasts(window).size(), 1);
    const QString message = Toasts(window).first();
    QVERIFY2(message.contains(QStringLiteral("settings.json.bad-20261113-101010")),
             qPrintable(message));
    QVERIFY(window.statusBar()->currentMessage().isEmpty());
    window.show();
    QTest::mouseClick(window.findChild<ToastStack*>()->GetToasts().first(), Qt::LeftButton);
    QVERIFY(Toasts(window).isEmpty());
}

void TestMainWindow::translation_showsChineseMenus()
{
    QTranslator translator;
    QVERIFY(translator.load(QStringLiteral(":/i18n/tsuzuku_zh_TW.qm")));
    QCoreApplication::installTranslator(&translator);
    MainWindow window(*settings_, paths_);
    // The keys as named with it: the arrows as arrows (R3-U02, M31.5); the
    // others English, Qt's own translation not loaded.
    const auto key = [](const char* keys) {
        return QKeySequence::fromString(QLatin1String(keys), QKeySequence::PortableText)
            .toString(QKeySequence::NativeText);
    };
    const QString back_key = key("Alt+Left");
    const QString forward_key = key("Alt+Right");
    const QString zoom_key = key("Ctrl+=");
    QCoreApplication::removeTranslator(&translator);
    QVERIFY2(back_key.endsWith(u'←'), qPrintable(back_key));

    QCOMPARE(window.findChild<QMenu*>(QStringLiteral("menuFile"))->title(),
             QStringLiteral("檔案(&F)"));
    QCOMPARE(window.findChild<QMenu*>(QStringLiteral("menuView"))->title(),
             QStringLiteral("檢視(&V)"));
    QCOMPARE(window.findChild<QMenu*>(QStringLiteral("menuGo"))->title(),
             QStringLiteral("前往(&G)"));
    QCOMPARE(window.findChild<QMenu*>(QStringLiteral("menuHelp"))->title(),
             QStringLiteral("說明(&H)"));
    // The display mode's name on its button, without the menu's "(&N)"; so
    // the tooltips, with the keys in the full-width brackets (M26). Back and
    // forward are 返回 and 前進 (M7, 圖 7): the next and previous page are
    // the pages'.
    QCOMPARE(window.findChild<QToolButton*>(QStringLiteral("displayModeButton"))->text(),
             QStringLiteral("符合視窗"));
    QCOMPARE(Action(window, "action_global_go_back")->toolTip(),
             QStringLiteral("返回（%1）").arg(back_key));
    QCOMPARE(Action(window, "action_global_go_forward")->toolTip(),
             QStringLiteral("前進（%1）").arg(forward_key));
    QCOMPARE(Action(window, "actionZoomIn")->toolTip(),
             QStringLiteral("放大縮圖（%1）").arg(zoom_key));
    QCOMPARE(Action(window, "action_global_toggle_fullscreen")->toolTip(),
             QStringLiteral("全螢幕（%1）").arg(key("F11")));
    QCOMPARE(window.findChild<QToolButton*>(QStringLiteral("displayModeButton"))->toolTip(),
             QStringLiteral("顯示方式"));
    // So the star's.
    QCOMPARE(window.findChild<QAction*>(QStringLiteral("bookmarkStarAction"))->toolTip(),
             QStringLiteral("將這個位置加入書籤（%1）").arg(key("Ctrl+D")));
}

void TestMainWindow::navigate_folder_showsLocationInTitleAndToolBar()
{
    MainWindow window(*settings_, paths_);
    NavigateAndWait(window, Data(QStringLiteral("作品A")));
    QCOMPARE(window.windowTitle(), QStringLiteral("作品A - Tsuzuku"));
    QCOMPARE(window.findChild<QLineEdit*>(QStringLiteral("locationEdit"))->text(),
             QDir::toNativeSeparators(Data(QStringLiteral("作品A"))));
}

void TestMainWindow::navigate_folder_showsItemCountsInStatusBar()
{
    MainWindow window(*settings_, paths_);
    NavigateAndWait(window, Data(QStringLiteral("作品A")));
    const QLabel* counts = window.findChild<QLabel*>(QStringLiteral("itemCountLabel"));
    QVERIFY(counts != nullptr);
    QCOMPARE(counts->text(), QStringLiteral("1 folder, 1 archive, 2 images, 1 other file"));

    NavigateAndWait(window, Data(QStringLiteral("作品A/第1話")));
    QCOMPARE(counts->text(), QStringLiteral("1 image"));
}

void TestMainWindow::select_image_showsSizeInStatusBar()
{
    MainWindow window(*settings_, paths_);
    NavigateAndWait(window, Data(QStringLiteral("作品A")));
    QListView* list = List(window);
    // Folders and archives come first: 第1話, 第2卷.zip, 001.jpg, 002.jpg, notes.txt
    list->setCurrentIndex(list->model()->index(2, 0));
    const QLabel* selection = window.findChild<QLabel*>(QStringLiteral("selectionLabel"));
    QVERIFY(selection != nullptr);
    QVERIFY2(selection->text().startsWith(FileSizeText(2048)), qPrintable(selection->text()));
}

void TestMainWindow::select_image_showsItsDimensionsOnceItsThumbnailIsMade()
{
    // M7-04: before the file's size, known from the thumbnail made of it.
    const QString album = Data(QStringLiteral("畫冊"));
    CreateImages(album, {QStringLiteral("001.png"), QStringLiteral("002.png")});
    MainWindow window(*settings_, paths_);
    NavigateAndWait(window, album);
    ShowWithFocusInList(window);  // the thumbnails in view are made
    QListView* list = List(window);
    list->setCurrentIndex(list->model()->index(1, 0));  // 002.png, 64 × 48
    const QLabel* selection = window.findChild<QLabel*>(QStringLiteral("selectionLabel"));
    const QString size = FileSizeText(QFileInfo(album + QStringLiteral("/002.png")).size());
    QTRY_COMPARE(selection->text().section(QStringLiteral("  ·  "), 0, 1),
                 QStringLiteral("64 × 48  ·  %1").arg(size));
}

void TestMainWindow::select_severalItems_showsCountAndSizeOfTheFilesInStatusBar()
{
    MainWindow window(*settings_, paths_);
    NavigateAndWait(window, Data(QStringLiteral("作品A")));
    QListView* list = List(window);
    const QLabel* selection = window.findChild<QLabel*>(QStringLiteral("selectionLabel"));
    // 第1話 (a folder, not counted in the size), 001.jpg (2048) and 002.jpg (100).
    for (const int row : {0, 2, 3}) {
        list->selectionModel()->select(list->model()->index(row, 0), QItemSelectionModel::Select);
    }
    QCOMPARE(selection->text(), QStringLiteral("3 items selected, %1").arg(FileSizeText(2148)));
    // The folder and the archive: the archive counts as a file.
    list->selectionModel()->select(list->model()->index(0, 0), QItemSelectionModel::ClearAndSelect);
    list->selectionModel()->select(list->model()->index(1, 0), QItemSelectionModel::Select);
    QCOMPARE(selection->text(), QStringLiteral("2 items selected, %1").arg(FileSizeText(300)));
}

void TestMainWindow::thumbnailSize_changedInTheView_isCheckedInTheMenuAndSaved()
{
    MainWindow window(*settings_, paths_);
    NavigateAndWait(window, Data(QStringLiteral("作品A")));
    QVERIFY(Action(window, "actionThumbnailSize200")->isChecked());
    ShowWithFocusInList(window);
    QTest::keyClick(List(window), Qt::Key_Equal, Qt::ControlModifier);
    QCOMPARE(settings_->GetThumbnailSize(), 256);
    QVERIFY(Action(window, "actionThumbnailSize256")->isChecked());
    QVERIFY(!Action(window, "actionThumbnailSize200")->isChecked());
    // Saved without waiting for the window to close.
    QTRY_COMPARE(SavedSettings()->GetThumbnailSize(), 256);
}

void TestMainWindow::viewMenu_thumbnailSizeStep_changesTheView()
{
    MainWindow window(*settings_, paths_);
    const QMenu* sizes = window.findChild<QMenu*>(QStringLiteral("menuThumbnailSize"));
    QVERIFY(sizes != nullptr);
    // The thumbnail mode's zooming (M26.5; its own actions before).
    QVERIFY(sizes->actions().contains(Action(window, "action_thumbnail_mode_zoom_in")));
    QVERIFY(sizes->actions().contains(Action(window, "action_thumbnail_mode_zoom_out")));
    Action(window, "actionThumbnailSize320")->trigger();
    QCOMPARE(window.findChild<ThumbnailPanel*>()->GetThumbnailSize(), 320);
    QCOMPARE(settings_->GetThumbnailSize(), 320);
}

void TestMainWindow::viewMenu_showFilenames_togglesTheNamesAndIsSaved()
{
    MainWindow window(*settings_, paths_);
    const ThumbnailPanel* panel = window.findChild<ThumbnailPanel*>();
    QAction* names = Action(window, "actionShowFilenames");
    QVERIFY(names->isChecked());
    QVERIFY(panel->GetCellSize().height() > panel->GetCellSize().width());
    names->trigger();
    QVERIFY(!names->isChecked());
    QCOMPARE(panel->GetCellSize().height(), panel->GetCellSize().width());
    QVERIFY(!settings_->GetShowFilenames());
    QTRY_VERIFY(!SavedSettings()->GetShowFilenames());
}

void TestMainWindow::construct_namesHiddenInSettings_startsWithoutNames()
{
    settings_->SetShowFilenames(false);
    MainWindow window(*settings_, paths_);
    const ThumbnailPanel* panel = window.findChild<ThumbnailPanel*>();
    QVERIFY(!Action(window, "actionShowFilenames")->isChecked());
    QCOMPARE(panel->GetCellSize().height(), panel->GetCellSize().width());
}

void TestMainWindow::menus_fileAndEdit_haveTheFileOperations()
{
    MainWindow window(*settings_, paths_);
    const QMenu* file = window.findChild<QMenu*>(QStringLiteral("menuFile"));
    const QMenu* edit = window.findChild<QMenu*>(QStringLiteral("menuEdit"));
    QVERIFY(file != nullptr && edit != nullptr);
    for (const char* name : {"action_global_open_externally", "action_global_show_in_explorer",
                             "action_global_move_to_trash", "action_global_rename"}) {
        QVERIFY2(file->actions().contains(Action(window, name)), name);
    }
    QVERIFY(edit->actions().contains(Action(window, "action_global_copy_image")));
    QVERIFY(edit->actions().contains(Action(window, "action_thumbnail_mode_select_all")));
    // M6.5 (figure 1): cut, copy and paste, before copying the image.
    QStringList names;
    for (const QAction* action : edit->actions()) {
        if (!action->isSeparator()) {
            names << action->objectName();
        }
    }
    // M16.6: the search after them. M29.5: redoing after undoing (圖 3).
    QCOMPARE(names,
             (QStringList{
                 QStringLiteral("action_global_undo"), QStringLiteral("action_global_redo"),
                 QStringLiteral("action_global_cut"), QStringLiteral("action_global_copy"),
                 QStringLiteral("action_global_paste"), QStringLiteral("action_global_copy_image"),
                 QStringLiteral("action_thumbnail_mode_select_all"),
                 QStringLiteral("action_thumbnail_mode_search")}));
}

void TestMainWindow::contextMenu_forItems_hasTheItemActions()
{
    MainWindow window(*settings_, paths_);
    const std::unique_ptr<QMenu> menu(window.CreateContextMenu(true));
    for (const char* name :
         {"action_thumbnail_mode_open_selected", "action_global_open_externally",
          "action_global_show_in_explorer", "action_global_cut", "action_global_copy",
          "action_global_copy_image", "action_global_move_to_trash", "action_global_rename"}) {
        QVERIFY2(menu->actions().contains(Action(window, name)), name);
    }
    QVERIFY(!menu->actions().contains(Action(window, "action_global_paste")));
    // M30: the programs to open with, under opening with the first.
    const QList<QAction*> actions = menu->actions();
    const qsizetype open_with =
        actions.indexOf(window.GetFileActions().GetOpenWithMenu()->menuAction());
    QCOMPARE(open_with, actions.indexOf(Action(window, "action_global_open_externally")) + 1);
}

void TestMainWindow::contextMenu_forEmptySpace_hasTheViewActions()
{
    MainWindow window(*settings_, paths_);
    const std::unique_ptr<QMenu> menu(window.CreateContextMenu(false));
    const QList<QAction*> actions = menu->actions();
    QVERIFY(actions.contains(Action(window, "actionShowFilenames")));
    QVERIFY(actions.contains(Action(window, "action_global_refresh")));
    QVERIFY(actions.contains(Action(window, "action_global_show_in_explorer")));
    QVERIFY(!actions.contains(Action(window, "action_global_move_to_trash")));
    // Pasting into the folder shown, undoing (M6.5, figure 3) and redoing,
    // first: redoing left out in M29.5, its R Refresh's here, back with D
    // (R3-U31, M31.5).
    QCOMPARE(actions.at(0), Action(window, "action_global_paste"));
    QCOMPARE(actions.at(1), Action(window, "action_global_undo"));
    QCOMPARE(actions.at(2), Action(window, "action_global_redo"));
    // The thumbnail sizes and the sort order, as submenus.
    QStringList submenus;
    for (const QAction* action : actions) {
        if (action->menu() != nullptr) {
            for (const QAction* item : action->menu()->actions()) {
                submenus << item->objectName();
            }
        }
    }
    QVERIFY(submenus.contains(QStringLiteral("actionThumbnailSize200")));
    QVERIFY(submenus.contains(QStringLiteral("actionSortByName")));
}

void TestMainWindow::contextMenu_forEmptySpace_makesANewFolder()
{
    // M10-03: in the folder shown, not for the items.
    const QString album = Data(QStringLiteral("畫冊"));
    CreateImages(album, {QStringLiteral("001.png")});
    MainWindow window(*settings_, paths_);
    NavigateAndWait(window, album);
    const std::unique_ptr<QMenu> empty_space(window.CreateContextMenu(false));
    const std::unique_ptr<QMenu> items(window.CreateContextMenu(true));
    QAction* new_folder = Action(window, "action_global_new_folder");
    QVERIFY(empty_space->actions().contains(new_folder));
    QVERIFY(!items->actions().contains(new_folder));
    QCOMPARE(new_folder->shortcut(), QKeySequence(QStringLiteral("Ctrl+Shift+N")));

    new_folder->trigger();

    QTRY_VERIFY(QFileInfo(album + QStringLiteral("/New folder")).isDir());
}

void TestMainWindow::contextMenu_archive_hasTheEncodingsOfItsNames()
{
    // docs/milestones/M17-rar-7z.md, 圖 1: on the empty space in an archive,
    // before Refresh, and on an archive; the encoding detected in brackets.
    const QString folder = Data(QStringLiteral("編碼"));
    const QString zip = folder + QStringLiteral("/第1卷.zip");
    CreateZip(zip, {test::ZipEntry{.name = kShiftJisCover, .data = "1"}});
    MainWindow window(*settings_, paths_);
    NavigateAndWait(window, zip);  // opened: what its names need is known
    const std::unique_ptr<QMenu> inside(window.CreateContextMenu(false));
    const QMenu* encodings = inside->findChild<QMenu*>(QStringLiteral("menuNameEncoding"));
    QVERIFY(encodings != nullptr);
    QVERIFY(encodings->menuAction()->isEnabled());
    QStringList texts;
    for (const QAction* action : encodings->actions()) {
        texts << action->text();
    }
    QCOMPARE(texts, (QStringList{QStringLiteral("Automatic (Shift-JIS)"),
                                 QStringLiteral("Japanese (Shift-JIS)"),
                                 QStringLiteral("Traditional Chinese (Big5)"),
                                 QStringLiteral("Simplified Chinese (GBK)"),
                                 QStringLiteral("Korean (EUC-KR)"), QStringLiteral("UTF-8")}));
    QVERIFY(encodings->actions().at(0)->isChecked());
    const QList<QAction*> actions = inside->actions();
    QCOMPARE(actions.indexOf(encodings->menuAction()) + 1,
             actions.indexOf(Action(window, "action_global_refresh")));

    NavigateAndWait(window, folder);
    QListView* list = List(window);
    list->setCurrentIndex(list->model()->index(0, 0));  // the archive
    const std::unique_ptr<QMenu> on_item(window.CreateContextMenu(true));
    QVERIFY(on_item->findChild<QMenu*>(QStringLiteral("menuNameEncoding")) != nullptr);
}

void TestMainWindow::contextMenu_folderNamedAsAnArchive_noEncodingsOfNames()
{
    // A folder named like an archive is listed as a folder (M9): its names
    // are the system's, with no encoding to choose (M17's review).
    const QString folder = Data(QStringLiteral("像壓縮檔的資料夾.cbz"));
    QVERIFY(QDir().mkpath(folder));
    QFile page(folder + QStringLiteral("/001.jpg"));
    QVERIFY(page.open(QIODevice::WriteOnly));
    page.close();
    MainWindow window(*settings_, paths_);
    NavigateAndWait(window, folder);
    QVERIFY(!window.GetNavigator().GetError());
    const std::unique_ptr<QMenu> menu(window.CreateContextMenu(false));
    QVERIFY(menu->findChild<QMenu*>(QStringLiteral("menuNameEncoding")) == nullptr);
}

void TestMainWindow::contextMenu_archive_encodingsLetterOfItsOwn()
{
    // In the menus with the encodings of the names (on an archive, on the
    // empty space in one), their letter is no other item's: pressing it opens
    // them. Their &E was Show in Explorer's too, which then needed Enter
    // (M17's review).
    const QString folder = Data(QStringLiteral("字母"));
    const QString zip = folder + QStringLiteral("/第1卷.zip");
    CreateZip(zip, {test::ZipEntry{.name = kShiftJisCover, .data = "1"}});
    MainWindow window(*settings_, paths_);
    NavigateAndWait(window, zip);
    const std::unique_ptr<QMenu> inside(window.CreateContextMenu(false));
    NavigateAndWait(window, folder);
    QListView* list = List(window);
    list->setCurrentIndex(list->model()->index(0, 0));  // the archive
    const std::unique_ptr<QMenu> on_item(window.CreateContextMenu(true));
    for (const QMenu* menu : {inside.get(), on_item.get()}) {
        const QMenu* encodings = menu->findChild<QMenu*>(QStringLiteral("menuNameEncoding"));
        QVERIFY(encodings != nullptr);
        const QChar letter = MnemonicOf(encodings->menuAction()->text());
        QVERIFY(!letter.isNull());
        for (const QAction* action : menu->actions()) {
            QVERIFY2(action == encodings->menuAction() || MnemonicOf(action->text()) != letter,
                     qPrintable(QStringLiteral("%1: %2").arg(letter).arg(action->text())));
        }
    }
}

void TestMainWindow::contextMenu_nameEncodingChosen_listsTheArchiveFromItsTop()
{
    // In the encoding chosen, while the program runs: the paths in it may
    // change, so it is listed again from its top.
    const QString folder = Data(QStringLiteral("編碼"));
    const QString zip = folder + QStringLiteral("/第1卷.zip");
    CreateZip(zip, {test::ZipEntry{.name = kShiftJisCover, .data = "1"},
                    test::ZipEntry{.name = "chapter/001.jpg", .data = "2"}});
    MainWindow window(*settings_, paths_);
    {
        QSignalSpy ready(&window.GetNavigator(), &ContentNavigator::ItemsReady);
        window.GetNavigator().Navigate(VfsPath{zip, QStringLiteral("chapter")});
        QVERIFY(ready.wait());
    }
    {
        const std::unique_ptr<QMenu> menu(window.CreateContextMenu(false));
        QSignalSpy ready(&window.GetNavigator(), &ContentNavigator::ItemsReady);
        menu->findChild<QMenu*>(QStringLiteral("menuNameEncoding"))->actions().at(3)->trigger();
        QVERIFY(ready.wait());  // GBK
    }
    QCOMPARE(window.GetNavigator().GetLocation(), (VfsPath{zip, QString()}));
    const QString gbk = FilenameDecoder(FilenameDecoder::Encoding::Gbk).Decode(kShiftJisCover);
    QStringList names;
    for (const VfsNode& node : window.GetNavigator().GetItems()) {
        names << node.name;
    }
    QVERIFY2(names.contains(gbk), qPrintable(names.join(u'\n')));

    // Remembered: the folder beside, then in it again.
    NavigateAndWait(window, folder);
    NavigateAndWait(window, zip);
    names.clear();
    for (const VfsNode& node : window.GetNavigator().GetItems()) {
        names << node.name;
    }
    QVERIFY2(names.contains(gbk), qPrintable(names.join(u'\n')));
    const std::unique_ptr<QMenu> menu(window.CreateContextMenu(false));
    const QMenu* encodings = menu->findChild<QMenu*>(QStringLiteral("menuNameEncoding"));
    QVERIFY(encodings->actions().at(3)->isChecked());
    QCOMPARE(encodings->actions().at(0)->text(), QStringLiteral("Automatic (Shift-JIS)"));
}

void TestMainWindow::contextMenu_nameEncodingChosen_backDoesNotGoToItsOldPaths()
{
    // The paths in the archive change with the encoding of its names: none
    // of the old ones stays in the history (M17's review: Back went to the
    // folder's old path, which was not found), as for the encoding in the
    // settings (ResetPathsInArchives()).
    const QString folder = Data(QStringLiteral("編碼與上一頁"));
    const QString zip = folder + QStringLiteral("/第1卷.zip");
    const QByteArray chapter("\x91\xE6\x31\x98\x62");  // 第1話 in Shift-JIS
    CreateZip(zip, {test::ZipEntry{.name = chapter + "/001.jpg", .data = "1"}});
    MainWindow window(*settings_, paths_);
    ContentNavigator& navigator = window.GetNavigator();
    NavigateAndWait(window, folder);
    {
        QSignalSpy ready(&navigator, &ContentNavigator::ItemsReady);
        navigator.Navigate(VfsPath{zip, QStringLiteral("第1話")});
        QVERIFY(ready.wait());
    }
    QVERIFY(!navigator.GetError());
    {
        const std::unique_ptr<QMenu> menu(window.CreateContextMenu(false));
        QSignalSpy ready(&navigator, &ContentNavigator::ItemsReady);
        menu->findChild<QMenu*>(QStringLiteral("menuNameEncoding"))->actions().at(3)->trigger();
        QVERIFY(ready.wait());  // GBK: the folder has another name
    }
    QCOMPARE(navigator.GetLocation(), (VfsPath{zip, QString()}));
    {
        QSignalSpy ready(&navigator, &ContentNavigator::ItemsReady);
        QVERIFY(navigator.GoBack());
        QVERIFY(ready.wait());
    }
    QVERIFY2(!navigator.GetError(), qPrintable(navigator.GetLocation().ToDisplayString()));
    QCOMPARE(navigator.GetLocation(), (VfsPath{folder, QString()}));
}

#if !defined(Q_OS_WIN) && !defined(Q_OS_MACOS)
void TestMainWindow::itemsReady_namesNotUtf8_toldOnceAVisit()
{
    // A folder of names that are not UTF-8 looked empty, without a word
    // (R2-P02): the bottom right says how many cannot be shown; listed again
    // (F5, after a file operation), not again. A hint of the location left, it
    // goes elsewhere (M9.5-01); back, it is told again.
    const QString folder = Data(QStringLiteral("名稱不是 UTF-8"));
    QVERIFY(QDir().mkpath(folder));
    QVERIFY(test::MakeRawFile(folder, test::kShiftJisName));
    const auto remove = qScopeGuard([&folder] { test::RemoveRaw(folder, test::kShiftJisName); });
    MainWindow window(*settings_, paths_);
    window.findChild<ToastStack*>()->SetTimedMs(600000);  // none goes meanwhile
    const auto told = [&window] {
        return Toasts(window).filter(QStringLiteral("UTF-8")).size();
    };
    NavigateAndWait(window, folder);
    QCOMPARE(told(), 1);
    QVERIFY2(Toasts(window)
                 .filter(QStringLiteral("UTF-8"))
                 .first()
                 .startsWith(QStringLiteral("An item")),
             qPrintable(Toasts(window).join(u'|')));
    {
        QSignalSpy ready(&window.GetNavigator(), &ContentNavigator::ItemsReady);
        window.GetNavigator().Refresh();
        QVERIFY(ready.wait());
    }
    QCOMPARE(told(), 1);
    NavigateAndWait(window, data_->path());
    QCOMPARE(told(), 0);
    NavigateAndWait(window, folder);
    QCOMPARE(told(), 1);
}
#endif

void TestMainWindow::contextMenu_namesInUnicode_noEncodingToChoose()
{
    // Names all in UTF-8 need no encoding: greyed out. In a folder, and on
    // what is not an archive, there is none.
    const QString folder = Data(QStringLiteral("編碼"));
    const QString zip = folder + QStringLiteral("/第1卷.zip");
    CreateZip(zip, {test::ZipEntry{.name = "表紙.jpg", .data = "1", .utf8 = true}});
    CreateFile(folder + QStringLiteral("/001.jpg"));
    MainWindow window(*settings_, paths_);
    NavigateAndWait(window, zip);
    const std::unique_ptr<QMenu> inside(window.CreateContextMenu(false));
    const QMenu* encodings = inside->findChild<QMenu*>(QStringLiteral("menuNameEncoding"));
    QVERIFY(encodings != nullptr);
    QVERIFY(!encodings->menuAction()->isEnabled());

    NavigateAndWait(window, folder);
    const std::unique_ptr<QMenu> empty_space(window.CreateContextMenu(false));
    QVERIFY(empty_space->findChild<QMenu*>(QStringLiteral("menuNameEncoding")) == nullptr);
    QListView* list = List(window);
    list->setCurrentIndex(list->model()->index(1, 0));  // the image, after the archive
    const std::unique_ptr<QMenu> on_image(window.CreateContextMenu(true));
    QVERIFY(on_image->findChild<QMenu*>(QStringLiteral("menuNameEncoding")) == nullptr);
}

void TestMainWindow::locationField_deleteKey_isNotTheDeleteShortcut()
{
    // The location field takes Delete (as it takes Ctrl+C), so that pressing
    // it there never deletes the selected items.
    MainWindow window(*settings_, paths_);
    QLineEdit* location = window.findChild<QLineEdit*>(QStringLiteral("locationEdit"));
    QKeyEvent override(QEvent::ShortcutOverride, Qt::Key_Delete, Qt::NoModifier);
    override.ignore();
    QApplication::sendEvent(location, &override);
    QVERIFY(override.isAccepted());
    QKeyEvent copy(QEvent::ShortcutOverride, Qt::Key_C, Qt::ControlModifier);
    copy.ignore();
    QApplication::sendEvent(location, &copy);
    QVERIFY(copy.isAccepted());
}

void TestMainWindow::locationField_changedDeleteShortcut_isNotTheDeleteShortcut()
{
    // Delete moved to another key (on the shortcuts tab): pressed in the
    // location field, that key does not delete the selected items either. A
    // key no other action has (Ctrl+Shift+D shifts the pages since M13-01).
    settings_->SetKeyboardShortcuts(QJsonObject{
        {QStringLiteral("global"),
         QJsonObject{{QStringLiteral("move_to_trash"), QStringLiteral("Ctrl+Shift+K")}}}});
    MainWindow window(*settings_, paths_);
    QLineEdit* location = window.findChild<QLineEdit*>(QStringLiteral("locationEdit"));
    QKeyEvent changed(QEvent::ShortcutOverride, Qt::Key_K, Qt::ControlModifier | Qt::ShiftModifier);
    changed.ignore();
    QApplication::sendEvent(location, &changed);
    QVERIFY(changed.isAccepted());
    // Delete still edits the text.
    QKeyEvent delete_key(QEvent::ShortcutOverride, Qt::Key_Delete, Qt::NoModifier);
    delete_key.ignore();
    QApplication::sendEvent(location, &delete_key);
    QVERIFY(delete_key.isAccepted());
    // Nor does F2 rename the selected item while typing there (M6-05).
    QKeyEvent rename(QEvent::ShortcutOverride, Qt::Key_F2, Qt::NoModifier);
    rename.ignore();
    QApplication::sendEvent(location, &rename);
    QVERIFY(rename.isAccepted());
}

void TestMainWindow::locationField_cutCopyPaste_editTheText()
{
    // Typing a path, Ctrl+X, C, V and Z are the text's (M6.5): they never
    // cut, copy or paste files there.
    MainWindow window(*settings_, paths_);
    QLineEdit* location = window.findChild<QLineEdit*>(QStringLiteral("locationEdit"));
    for (const Qt::Key key : {Qt::Key_X, Qt::Key_C, Qt::Key_V, Qt::Key_Z, Qt::Key_A}) {
        QKeyEvent override(QEvent::ShortcutOverride, key, Qt::ControlModifier);
        override.ignore();
        QApplication::sendEvent(location, &override);
        QVERIFY2(override.isAccepted(), qPrintable(QKeySequence(key).toString()));
    }
}

void TestMainWindow::locationField_changedCutCopyPaste_doNotWorkOnFiles()
{
    // Moved to other keys, they do not work on files there either; nor do
    // the other file operations (copying the image, showing in Explorer).
    settings_->SetKeyboardShortcuts(
        QJsonObject{{QStringLiteral("global"),
                     QJsonObject{{QStringLiteral("cut"), QStringLiteral("Alt+X")},
                                 {QStringLiteral("copy"), QStringLiteral("Alt+C")},
                                 {QStringLiteral("paste"), QStringLiteral("Alt+V")},
                                 {QStringLiteral("undo"), QStringLiteral("Alt+Z")}}}});
    MainWindow window(*settings_, paths_);
    QLineEdit* location = window.findChild<QLineEdit*>(QStringLiteral("locationEdit"));
    const QList<std::pair<Qt::Key, Qt::KeyboardModifiers>> keys{
        {Qt::Key_X, Qt::AltModifier},
        {Qt::Key_C, Qt::AltModifier},
        {Qt::Key_V, Qt::AltModifier},
        {Qt::Key_Z, Qt::AltModifier},
        {Qt::Key_C, Qt::ControlModifier | Qt::ShiftModifier},
        {Qt::Key_E, Qt::ControlModifier | Qt::ShiftModifier}};
    for (const auto& [key, modifiers] : keys) {
        QKeyEvent override(QEvent::ShortcutOverride, key, modifiers);
        override.ignore();
        QApplication::sendEvent(location, &override);
        QVERIFY2(override.isAccepted(),
                 qPrintable(QKeySequence(QKeyCombination(modifiers, key)).toString()));
    }
}

void TestMainWindow::locationField_enterAndEscape_areNotShortcuts()
{
    // M14-10: Enter opens the path typed there and Esc puts the location
    // back, whatever keys the shortcuts have; with Ctrl or Shift too, as the
    // field takes them all (code review: they went to shortcuts there were).
    MainWindow window(*settings_, paths_);
    QLineEdit* location = window.findChild<QLineEdit*>(QStringLiteral("locationEdit"));
    const QList<std::pair<Qt::Key, Qt::KeyboardModifiers>> keys{
        {Qt::Key_Return, Qt::NoModifier},
        {Qt::Key_Enter, Qt::KeypadModifier},
        {Qt::Key_Escape, Qt::NoModifier},
        {Qt::Key_Return, Qt::ControlModifier},
        {Qt::Key_Enter, Qt::KeypadModifier | Qt::ShiftModifier},
        {Qt::Key_Escape, Qt::ShiftModifier}};
    for (const auto& [key, modifiers] : keys) {
        QKeyEvent override(QEvent::ShortcutOverride, key, modifiers);
        override.ignore();
        QApplication::sendEvent(location, &override);
        QVERIFY2(override.isAccepted(),
                 qPrintable(QKeySequence(QKeyCombination(modifiers, key)).toString()));
    }
}

void TestMainWindow::zoomField_enterAndEscape_areNotShortcuts()
{
    // MW-08 (M31.5): Enter applies the scale typed in the status bar's field
    // and Esc gives it up, as in the location field (M14-10): a global action
    // set to one of them took it there.
    MainWindow window(*settings_, paths_);
    QLineEdit* zoom = window.findChild<QLineEdit*>(QStringLiteral("zoomInput"));
    QVERIFY(zoom != nullptr);
    const QList<std::pair<Qt::Key, Qt::KeyboardModifiers>> keys{
        {Qt::Key_Return, Qt::NoModifier},
        {Qt::Key_Enter, Qt::KeypadModifier},
        {Qt::Key_Escape, Qt::NoModifier},
        {Qt::Key_Return, Qt::ControlModifier}};
    for (const auto& [key, modifiers] : keys) {
        QKeyEvent override(QEvent::ShortcutOverride, key, modifiers);
        override.ignore();
        QApplication::sendEvent(zoom, &override);
        QVERIFY2(override.isAccepted(),
                 qPrintable(QKeySequence(QKeyCombination(modifiers, key)).toString()));
    }
}

void TestMainWindow::imageInfo_keyAgain_closesIt()
{
    // R2-U160 (M31.5): Ctrl+I again showed the image information again, and
    // with the focus in it Ctrl+I did nothing: it closes now, from the
    // window or from the dialog.
    const QString folder = Data(QStringLiteral("資訊"));
    CreateImages(folder, {QStringLiteral("001.png"), QStringLiteral("002.png")});
    MainWindow window(*settings_, paths_);
    NavigateAndWait(window, folder);
    ShowWithFocusInList(window);
    List(window)->setCurrentIndex(List(window)->model()->index(0, 0));
    QTest::keyClick(List(window), Qt::Key_I, Qt::ControlModifier);
    auto* info = window.findChild<QDialog*>(QStringLiteral("imageInfoDialog"));
    QVERIFY(info != nullptr);
    QTRY_VERIFY(info->isVisible());
    QTest::keyClick(List(window), Qt::Key_I, Qt::ControlModifier);
    QTRY_VERIFY(!info->isVisible());
    QTest::keyClick(List(window), Qt::Key_I, Qt::ControlModifier);
    QTRY_VERIFY(info->isVisible());
    info->activateWindow();
    QVERIFY(QTest::qWaitForWindowActive(info));
    QTest::keyClick(info, Qt::Key_I, Qt::ControlModifier);
    QTRY_VERIFY(!info->isVisible());
}

void TestMainWindow::errorList_keyAgain_closesIt()
{
    // R2-U160 (M31.5): as the image information with Ctrl+E.
    MainWindow window(*settings_, paths_);
    window.show();
    QVERIFY(QTest::qWaitForWindowActive(&window));
    auto* list = window.findChild<QDialog*>(QStringLiteral("errorListDialog"));
    QTest::keyClick(&window, Qt::Key_E, Qt::ControlModifier);
    QTRY_VERIFY(list->isVisible());
    window.activateWindow();
    QVERIFY(QTest::qWaitForWindowActive(&window));
    QTest::keyClick(&window, Qt::Key_E, Qt::ControlModifier);
    QTRY_VERIFY(!list->isVisible());
    QTest::keyClick(&window, Qt::Key_E, Qt::ControlModifier);
    QTRY_VERIFY(list->isVisible());
    QVERIFY(QTest::qWaitForWindowActive(list));
    QTest::keyClick(list, Qt::Key_E, Qt::ControlModifier);
    QTRY_VERIFY(!list->isVisible());
}

void TestMainWindow::locationField_folderTypedAndEnter_opensItAsSet()
{
    // M14-10: a path typed there opens with Enter, as from the command line:
    // a folder with images in the mode set (M14-07). A click selects the
    // whole path, to type over it; the path is from the folder shown. The
    // keys go to the view, and the field shows where they are.
    settings_->SetOpenFolderMode(ViewMode::Preview);
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    NavigateAndWait(window, Data(QStringLiteral("作品A")));
    ShowWithFocusInList(window);
    auto* location = window.findChild<QLineEdit*>(QStringLiteral("locationEdit"));
    QTest::mouseClick(location, Qt::LeftButton);
    QVERIFY(location->hasFocus());
    QTRY_COMPARE(location->selectedText(), QDir::toNativeSeparators(Data(QStringLiteral("作品A"))));
    location->insert(QStringLiteral("第1話"));  // over the path
    QSignalSpy ready(&window.GetNavigator(), &ContentNavigator::ItemsReady);
    QTest::keyClick(location, Qt::Key_Return);
    QVERIFY(ready.wait());
    QCOMPARE(window.GetNavigator().GetLocation().host, Data(QStringLiteral("作品A/第1話")));
    QVERIFY(window.IsPreviewMode());
    QCOMPARE(Preview(window)->GetPagePath().host, Data(QStringLiteral("作品A/第1話/001.jpg")));
    QVERIFY(window.focusWidget() == Preview(window));
    QCOMPARE(location->text(),
             QDir::toNativeSeparators(Data(QStringLiteral("作品A/第1話/001.jpg"))));
}

void TestMainWindow::locationField_imageTypedAndEnter_opensItAsSet()
{
    // An image in the mode set for images (M14-08), here the reading mode;
    // pasted from File Explorer's Copy as path, in quotes.
    settings_->SetOpenImageMode(ViewMode::Reading);
    const QString album = Data(QStringLiteral("畫冊"));
    CreateImages(album, {QStringLiteral("001.png"), QStringLiteral("002.png")});
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    NavigateAndWait(window, Data(QStringLiteral("作品A")));
    ShowWithFocusInList(window);
    auto* location = window.findChild<QLineEdit*>(QStringLiteral("locationEdit"));
    QTest::mouseClick(location, Qt::LeftButton);
    QTRY_VERIFY(location->hasSelectedText());
    location->insert(
        QStringLiteral("\"%1\"").arg(QDir::toNativeSeparators(album + QStringLiteral("/002.png"))));
    QSignalSpy ready(&window.GetNavigator(), &ContentNavigator::ItemsReady);
    QTest::keyClick(location, Qt::Key_Return);
    QVERIFY(ready.wait());
    QVERIFY(window.IsReadingMode());
    QTRY_COMPARE(Reading(window)->GetCurrentPath().GetName(), QStringLiteral("002.png"));
    QVERIFY(window.focusWidget() == Reading(window));
}

void TestMainWindow::locationField_enterWithNothingTyped_onlyGivesTheKeysBack()
{
    // The path as shown, Enter: nothing is opened again (the page would go to
    // the preview mode, the mode for images); the keys go back to the page.
    const QString album = Data(QStringLiteral("畫冊"));
    CreateImages(album, {QStringLiteral("001.png"), QStringLiteral("002.png")});
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    EnterReadingIn(window, album, 1);
    auto* location = window.findChild<QLineEdit*>(QStringLiteral("locationEdit"));
    const QString shown = location->text();
    QTest::mouseClick(location, Qt::LeftButton);
    QTRY_VERIFY(location->hasSelectedText());
    QTest::keyClick(location, Qt::Key_Return);
    QVERIFY(window.IsReadingMode());
    QVERIFY(!window.GetNavigator().IsListing());
    QVERIFY(window.focusWidget() == Reading(window));
    QCOMPARE(location->text(), shown);
}

void TestMainWindow::locationField_draggedOnTheClickIntoIt_selectsWhatItWentOver()
{
    // The click that gives it the keys selects the whole path, though the
    // mouse moved a little meanwhile; dragged, what the drag went over, as
    // anywhere (code review: selected while the button was still down, a
    // move made the selection start at the beginning).
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    NavigateAndWait(window, Data(QStringLiteral("作品A")));
    ShowWithFocusInList(window);
    auto* location = window.findChild<QLineEdit*>(QStringLiteral("locationEdit"));
    const int y = location->height() / 2;
    const QPoint pressed(location->width() / 4, y);

    QTest::mousePress(location, Qt::LeftButton, Qt::NoModifier, pressed);
    QCoreApplication::processEvents();  // the button held a moment
    QTest::mouseMove(location, pressed + QPoint(1, 0));
    QTest::mouseRelease(location, Qt::LeftButton, Qt::NoModifier, pressed + QPoint(1, 0));
    QCoreApplication::processEvents();
    QCOMPARE(location->selectedText(), location->text());

    List(window)->setFocus();
    const QPoint dragged_to(location->width() / 2, y);
    QTest::mousePress(location, Qt::LeftButton, Qt::NoModifier, pressed);
    QCoreApplication::processEvents();
    QTest::mouseMove(location, dragged_to);
    QTest::mouseRelease(location, Qt::LeftButton, Qt::NoModifier, dragged_to);
    QCoreApplication::processEvents();
    QVERIFY(location->hasSelectedText());
    QVERIFY(location->selectionStart() > 0);
    QVERIFY(location->selectedText() != location->text());
}

void TestMainWindow::locationField_typing_keysEditTheText()
{
    // Typing there, 1, 2, 3 and Backspace are the text's: not the modes nor
    // going up. Enter with the text cleared shows the location again.
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    NavigateAndWait(window, Data(QStringLiteral("作品A")));
    ShowWithFocusInList(window);
    auto* location = window.findChild<QLineEdit*>(QStringLiteral("locationEdit"));
    QTest::mouseClick(location, Qt::LeftButton);
    QTRY_VERIFY(location->hasSelectedText());
    QTest::keyClicks(location, QStringLiteral("123"));
    QTest::keyClick(location, Qt::Key_Backspace);
    QCOMPARE(location->text(), QStringLiteral("12"));
    QVERIFY(IsThumbnailMode(window));
    QCOMPARE(window.GetNavigator().GetLocation().host, Data(QStringLiteral("作品A")));

    location->selectAll();
    QTest::keyClick(location, Qt::Key_Delete);
    QVERIFY(location->text().isEmpty());
    QTest::keyClick(location, Qt::Key_Return);
    QCOMPARE(location->text(), QDir::toNativeSeparators(Data(QStringLiteral("作品A"))));
    QCOMPARE(window.GetNavigator().GetLocation().host, Data(QStringLiteral("作品A")));
    QVERIFY(List(window)->hasFocus());
}

void TestMainWindow::searchField_typing_keysEditTheText()
{
    // docs/milestones/M16.6-thumbnail-search.md, 搜尋列中的按鍵: as in the
    // location field, 1, 2, 3, Backspace and Delete are the text's, and the
    // keys of the file operations whatever they are.
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    NavigateAndWait(window, Data(QStringLiteral("作品A")));
    ShowWithFocusInList(window);
    QTest::keyClick(List(window), Qt::Key_F, Qt::ControlModifier);
    auto* field = window.findChild<QLineEdit*>(QStringLiteral("searchField"));
    QVERIFY(field != nullptr);
    QTRY_VERIFY(field->hasFocus());
    QTest::keyClicks(field, QStringLiteral("123"));
    QTest::keyClick(field, Qt::Key_Backspace);
    QCOMPARE(field->text(), QStringLiteral("12"));
    QVERIFY(IsThumbnailMode(window));
    QCOMPARE(window.GetNavigator().GetLocation().host, Data(QStringLiteral("作品A")));
    field->selectAll();
    QTest::keyClick(field, Qt::Key_Delete);
    QVERIFY(field->text().isEmpty());
    for (const QKeyCombination keys :
         {QKeyCombination(Qt::Key_Delete), QKeyCombination(Qt::ControlModifier, Qt::Key_C),
          QKeyCombination(Qt::ControlModifier, Qt::Key_V), QKeyCombination(Qt::Key_F2)}) {
        QKeyEvent override(QEvent::ShortcutOverride, keys.key(), keys.keyboardModifiers());
        override.ignore();
        QApplication::sendEvent(field, &override);
        QVERIFY2(override.isAccepted(), qPrintable(QKeySequence(keys).toString()));
    }
}

void TestMainWindow::searchField_fileOperationOnEnter_eitherEnterIsTheTexts()
{
    // M26-01: a file operation on Ctrl+Return has the keypad's Ctrl+Enter
    // too; typing in a field, neither works on the files.
    settings_->SetKeyboardShortcuts(
        QJsonObject{{QStringLiteral("global"),
                     QJsonObject{{QStringLiteral("rename"), QStringLiteral("Ctrl+Return")}}}});
    MainWindow window(*settings_, paths_);
    auto* field = window.findChild<QLineEdit*>(QStringLiteral("searchField"));
    QVERIFY(field != nullptr);
    for (const QKeyCombination keys :
         {QKeyCombination(Qt::ControlModifier, Qt::Key_Return),
          QKeyCombination(Qt::ControlModifier | Qt::KeypadModifier, Qt::Key_Enter)}) {
        QKeyEvent override(QEvent::ShortcutOverride, keys.key(), keys.keyboardModifiers());
        override.ignore();
        QApplication::sendEvent(field, &override);
        QVERIFY2(override.isAccepted(), qPrintable(QKeySequence(keys).toString()));
    }
}

void TestMainWindow::search_editMenuItem_opensTheSearchBar()
{
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    NavigateAndWait(window, Data(QStringLiteral("作品A")));
    ShowWithFocusInList(window);
    QAction* search = Action(window, "action_thumbnail_mode_search");
    QVERIFY(Menu(window, "menuEdit")->actions().contains(search));
    QCOMPARE(search->text(), QStringLiteral("&Search"));
    QCOMPARE(search->shortcut(), QKeySequence(QStringLiteral("Ctrl+F")));
    auto* panel = window.findChild<ThumbnailPanel*>();
    QVERIFY(!panel->IsSearchOpen());
    search->trigger();
    QVERIFY(panel->IsSearchOpen());
    QTRY_VERIFY(panel->GetSearchField()->hasFocus());
}

void TestMainWindow::statusBar_searching_countsTheItemsFound()
{
    // docs/milestones/M16.6-thumbnail-search.md, 圖 1 and 圖 2.
    MainWindow window(*settings_, paths_);
    NavigateAndWait(window, Data(QStringLiteral("作品A")));
    auto* panel = window.findChild<ThumbnailPanel*>();
    const auto* counts = window.findChild<QLabel*>(QStringLiteral("itemCountLabel"));
    panel->SetFilterText(QStringLiteral("jpg"));
    QCOMPARE(counts->text(), QStringLiteral("Search results: 2 images (5 items in all)"));
    panel->SetFilterText(QStringLiteral("第"));
    QCOMPARE(counts->text(),
             QStringLiteral("Search results: 1 folder, 1 archive (5 items in all)"));
    panel->SetFilterText(QStringLiteral("xyz"));
    QCOMPARE(counts->text(), QStringLiteral("Search results: no items (5 items in all)"));
    panel->CloseSearch();
    QCOMPARE(counts->text(), QStringLiteral("1 folder, 1 archive, 2 images, 1 other file"));
    // Listed again while searching: still the items found.
    panel->SetFilterText(QStringLiteral("jpg"));
    CreateFile(Data(QStringLiteral("作品A/003.jpg")));
    QSignalSpy ready(&window.GetNavigator(), &ContentNavigator::ItemsReady);
    window.GetNavigator().Refresh();
    QVERIFY(ready.wait());
    QCOMPARE(counts->text(), QStringLiteral("Search results: 3 images (6 items in all)"));
    // One item in all.
    NavigateAndWait(window, Data(QStringLiteral("作品A/第1話")));
    panel->SetFilterText(QStringLiteral("xyz"));
    QCOMPARE(counts->text(), QStringLiteral("Search results: no items (1 item in all)"));
}

void TestMainWindow::statusBar_searchingWithNothingListed_noSearchResults()
{
    // The welcome, an empty folder: their messages, and no search results in
    // the status bar (M16.6 code review).
    MainWindow window(*settings_, paths_);
    auto* panel = window.findChild<ThumbnailPanel*>();
    const auto* counts = window.findChild<QLabel*>(QStringLiteral("itemCountLabel"));
    panel->SetFilterText(QStringLiteral("a"));
    QCOMPARE(counts->text(), QString());
    QVERIFY(QDir(data_->path()).mkpath(QStringLiteral("空的")));
    NavigateAndWait(window, Data(QStringLiteral("空的")));
    panel->SetFilterText(QStringLiteral("a"));
    QCOMPARE(counts->text(), QString());
}

void TestMainWindow::search_imageOpened_previewHasTheWholeFolderAndTheSearchStays()
{
    // docs/milestones/M16.6-thumbnail-search.md, 開啟與檔案操作 and 換位置時:
    // the folder's images in the preview mode; the search on coming back.
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    NavigateAndWait(window, Data(QStringLiteral("作品A")));
    ShowWithFocusInList(window);
    QTest::keyClick(List(window), Qt::Key_F, Qt::ControlModifier);
    auto* panel = window.findChild<ThumbnailPanel*>();
    QLineEdit* field = panel->GetSearchField();
    QTRY_VERIFY(field->hasFocus());
    QTest::keyClicks(field, QStringLiteral("001"));
    QTest::keyClick(field, Qt::Key_Return);  // to the image found
    QTRY_VERIFY(List(window)->hasFocus());
    QTest::keyClick(List(window), Qt::Key_Return);  // opened
    QVERIFY(window.IsPreviewMode());
    QCOMPARE(Preview(window)->GetPagePath().host, Data(QStringLiteral("作品A/001.jpg")));
    QCOMPARE(Preview(window)->GetPageCount(), 2);
    QVERIFY(!field->isVisible());  // with the thumbnails
    QTest::keyClick(Preview(window), Qt::Key_1);
    QVERIFY(IsThumbnailMode(window));
    QVERIFY(panel->IsSearchOpen());
    QVERIFY(field->isVisible());
    QCOMPARE(panel->GetFilterText(), QStringLiteral("001"));
    QCOMPARE(panel->GetCurrentNode()->name, QStringLiteral("001.jpg"));
}

void TestMainWindow::search_pageLeftNotFound_closesTheSearchAndSelectsThePage()
{
    // The page left in the preview mode is seen: the search hiding it goes.
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    NavigateAndWait(window, Data(QStringLiteral("作品A")));
    ShowWithFocusInList(window);
    auto* panel = window.findChild<ThumbnailPanel*>();
    panel->OpenSearch();
    QTest::keyClicks(panel->GetSearchField(), QStringLiteral("001"));
    QTest::keyClick(panel->GetSearchField(), Qt::Key_Return);
    QTRY_VERIFY(List(window)->hasFocus());
    QTest::keyClick(List(window), Qt::Key_Return);
    QVERIFY(window.IsPreviewMode());
    QTest::keyClick(Preview(window), Qt::Key_Right);
    QTRY_COMPARE(Preview(window)->GetPagePath().host, Data(QStringLiteral("作品A/002.jpg")));
    QTest::keyClick(Preview(window), Qt::Key_1);
    QVERIFY(IsThumbnailMode(window));
    QVERIFY(!panel->IsSearchOpen());
    QVERIFY(!panel->IsFiltered());
    QCOMPARE(panel->GetShownNodes().size(), 5);
    QCOMPARE(panel->GetCurrentNode()->name, QStringLiteral("002.jpg"));
    const auto* counts = window.findChild<QLabel*>(QStringLiteral("itemCountLabel"));
    QCOMPARE(counts->text(), QStringLiteral("1 folder, 1 archive, 2 images, 1 other file"));
}

void TestMainWindow::locationField_goneElsewhereWhileTyping_showsWhereItIs()
{
    // Gone to another folder another way while a path is typed there: the
    // toolbar's Back (its button leaves the field the keys), a folder dropped
    // while another window has the focus. What was typed goes; the field
    // shows where the window is (code review).
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    NavigateAndWait(window, Data(QStringLiteral("作品A")));
    NavigateAndWait(window, Data(QStringLiteral("作品A/第1話")));
    ShowWithFocusInList(window);
    auto* location = window.findChild<QLineEdit*>(QStringLiteral("locationEdit"));
    QTest::mouseClick(location, Qt::LeftButton);
    QTest::keyClicks(location, QStringLiteral("abc"));
    QSignalSpy ready(&window.GetNavigator(), &ContentNavigator::ItemsReady);
    Action(window, "action_global_go_back")->trigger();
    QVERIFY(ready.wait());
    QCOMPARE(location->text(), QDir::toNativeSeparators(Data(QStringLiteral("作品A"))));
    QVERIFY(!location->isModified());

    QTest::keyClicks(location, QStringLiteral("abc"));
    QFocusEvent out(QEvent::FocusOut, Qt::ActiveWindowFocusReason);
    QApplication::sendEvent(location, &out);
    QVERIFY(location->isModified());
    window.OpenPaths({Data(QStringLiteral("作品A/第1話"))});
    QVERIFY(ready.wait());
    QCOMPARE(location->text(), QDir::toNativeSeparators(Data(QStringLiteral("作品A/第1話"))));
}

void TestMainWindow::locationField_escape_showsTheLocationAgain()
{
    // Esc: the location again, the keys back to the page; the preview mode
    // stays (a second Esc, on the page, leaves it).
    const QString album = Data(QStringLiteral("畫冊"));
    CreateImages(album, {QStringLiteral("001.png"), QStringLiteral("002.png")});
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    EnterPreviewIn(window, album, 0);
    auto* location = window.findChild<QLineEdit*>(QStringLiteral("locationEdit"));
    const QString page = QDir::toNativeSeparators(album + QStringLiteral("/001.png"));
    QCOMPARE(location->text(), page);
    QTest::mouseClick(location, Qt::LeftButton);
    QTRY_VERIFY(location->hasSelectedText());
    QTest::keyClicks(location, QStringLiteral("abc"));
    QTest::keyClick(location, Qt::Key_Escape);
    QCOMPARE(location->text(), page);
    QVERIFY(!location->isModified());
    QVERIFY(window.IsPreviewMode());
    QVERIFY(window.focusWidget() == Preview(window));
    QTest::keyClick(Preview(window), Qt::Key_Escape);
    QVERIFY(IsThumbnailMode(window));
}

void TestMainWindow::locationField_focusElsewhere_showsTheLocationAgain()
{
    // A click elsewhere in the window: the location again. Not when another
    // window takes the focus, or the field's own menu (to paste, say): the
    // typing goes on after.
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    NavigateAndWait(window, Data(QStringLiteral("作品A")));
    ShowWithFocusInList(window);
    auto* location = window.findChild<QLineEdit*>(QStringLiteral("locationEdit"));
    const QString shown = location->text();
    QTest::mouseClick(location, Qt::LeftButton);
    QTRY_VERIFY(location->hasSelectedText());
    QTest::keyClicks(location, QStringLiteral("abc"));
    for (const Qt::FocusReason reason : {Qt::ActiveWindowFocusReason, Qt::PopupFocusReason}) {
        QFocusEvent out(QEvent::FocusOut, reason);
        QApplication::sendEvent(location, &out);
        QCOMPARE(location->text(), QStringLiteral("abc"));
    }
    QListView* list = List(window);
    QTest::mouseClick(list->viewport(), Qt::LeftButton, Qt::NoModifier,
                      QPoint(list->viewport()->width() - 5, list->viewport()->height() - 5));
    QVERIFY(list->hasFocus());
    QCOMPARE(location->text(), shown);
}

void TestMainWindow::locationField_whileTyping_theAutoHiddenBarsStay()
{
    // The bars auto-hidden in the preview mode: typing there, the top bar
    // stays though the mouse has left it; with the keys back on the page, it
    // hides as ever.
    settings_->SetBarMode(LayoutBar::Top, BarMode::AutoHide);
    const QString album = Data(QStringLiteral("畫冊"));
    CreateImages(album, {QStringLiteral("001.png"), QStringLiteral("002.png")});
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    EnterPreviewIn(window, album, 0);
    QWidget* page = Preview(window)->viewport();
    QTest::mouseMove(page, QPoint(400, 2));
    QTRY_VERIFY(IsTopBarShown(window));
    auto* location = window.findChild<QLineEdit*>(QStringLiteral("locationEdit"));
    QTest::mouseClick(location, Qt::LeftButton);
    QVERIFY(location->hasFocus());
    QTRY_VERIFY(location->hasSelectedText());
    QTest::keyClicks(location, QStringLiteral("abc"));
    // The mouse away: the time the bar waits before it hides passes (its
    // timer, seen after the window's own check).
    QSignalSpy waited(&window.GetTopBarHideTimer(), &QTimer::timeout);
    QTest::mouseMove(page, QPoint(400, 300));
    QVERIFY(waited.wait());
    QVERIFY(IsTopBarShown(window));
    QVERIFY(location->hasFocus());
    QCOMPARE(location->text(), QStringLiteral("abc"));
    QTest::keyClick(location, Qt::Key_Escape);
    QTRY_VERIFY(!ToolBar(window)->isVisible());
}

void TestMainWindow::locationField_shortcut_hasTheKeysItsTextSelected()
{
    // docs/milestones/M28-layout.md, 設計重點 8: Ctrl+L and Alt+D, as in a
    // browser and the file explorer, in each mode; Esc back as ever.
    const QString album = Data(QStringLiteral("畫冊"));
    CreateImages(album, {QStringLiteral("001.png"), QStringLiteral("002.png")});
    MainWindow window(*settings_, paths_);
    NavigateAndWait(window, album);
    ShowWithFocusInList(window);
    auto* location = window.findChild<QLineEdit*>(QStringLiteral("locationEdit"));
    QVERIFY(!location->text().isEmpty());
    QTest::keyClick(List(window), Qt::Key_L, Qt::ControlModifier);
    QVERIFY(location->hasFocus());
    QCOMPARE(location->selectedText(), location->text());
    QTest::keyClick(location, Qt::Key_Escape);
    QVERIFY(!location->hasFocus());

    EnterPreviewIn(window, album, 0);
    QTest::keyClick(Preview(window), Qt::Key_D, Qt::AltModifier);
    QVERIFY(location->hasFocus());
    QCOMPARE(location->selectedText(), location->text());
    location->deselect();
    QTest::keyClick(location, Qt::Key_L, Qt::ControlModifier);  // there: selected again
    QCOMPARE(location->selectedText(), location->text());
    QTest::keyClick(location, Qt::Key_Escape);
    QTRY_VERIFY(Preview(window)->hasFocus());
}

void TestMainWindow::locationField_shortcutTopBarAutoHidden_shownWhileTyping()
{
    // 設計重點 8: the auto-hidden top bar floats with it, stays while the
    // field has the keys, and hides once it has not, the mouse still (the
    // preview and the reading modes' bars hide; M28-01).
    settings_->SetBarMode(LayoutBar::Top, BarMode::AutoHide);
    const QString album = Data(QStringLiteral("畫冊"));
    CreateImages(album, {QStringLiteral("001.png"), QStringLiteral("002.png")});
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    EnterPreviewIn(window, album, 0);
    QVERIFY(!ToolBar(window)->isVisible());
    auto* location = window.findChild<QLineEdit*>(QStringLiteral("locationEdit"));
    QTest::keyClick(Preview(window), Qt::Key_L, Qt::ControlModifier);
    QVERIFY(IsTopBarShown(window));
    QVERIFY(location->hasFocus());
    QTest::keyClicks(location, QStringLiteral("abc"));
    QSignalSpy waited(&window.GetTopBarHideTimer(), &QTimer::timeout);
    QVERIFY(waited.wait());
    QVERIFY(IsTopBarShown(window));
    QCOMPARE(location->text(), QStringLiteral("abc"));
    QTest::keyClick(location, Qt::Key_Escape);
    QTRY_VERIFY(!ToolBar(window)->isVisible());
}

void TestMainWindow::locationField_clickedWhileTypingTheScale_hasTheKeys()
{
    // Typing the scale in the status bar (M14), a click into the location
    // field ends that, nothing applied, and the field has the keys: they do
    // not go back to the page.
    const QString album = Data(QStringLiteral("畫冊"));
    CreateImages(album, {QStringLiteral("001.png"), QStringLiteral("002.png")});
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    EnterPreviewIn(window, album, 0);
    const double scale = Preview(window)->GetGeometry().GetScale();
    auto* input = window.findChild<QLineEdit*>(QStringLiteral("zoomInput"));
    QTest::mouseClick(window.findChild<QLabel*>(QStringLiteral("zoomLabel")), Qt::LeftButton);
    QVERIFY(input->hasFocus());
    QTest::keyClicks(input, QStringLiteral("150"));
    auto* location = window.findChild<QLineEdit*>(QStringLiteral("locationEdit"));
    QTest::mouseClick(location, Qt::LeftButton);
    QVERIFY(!input->isVisible());
    QCOMPARE(Preview(window)->GetGeometry().GetScale(), scale);
    QVERIFY(location->hasFocus());
    QCOMPARE(location->selectedText(), location->text());
}

void TestMainWindow::locationField_sideButtonsOverIt_keysStayWithTheView()
{
    // The mouse's side buttons over the field move back and forward (M3), and
    // the keys do not go there to type: 1, 2, 3 are still the modes.
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    NavigateAndWait(window, Data(QStringLiteral("作品A")));
    NavigateAndWait(window, Data(QStringLiteral("作品A/第1話")));
    ShowWithFocusInList(window);
    auto* location = window.findChild<QLineEdit*>(QStringLiteral("locationEdit"));
    QSignalSpy ready(&window.GetNavigator(), &ContentNavigator::ItemsReady);
    QTest::mouseClick(location, Qt::XButton1);
    QVERIFY(ready.wait());
    QCOMPARE(window.GetNavigator().GetLocation().host, Data(QStringLiteral("作品A")));
    QVERIFY(List(window)->hasFocus());
    QVERIFY(!location->hasSelectedText());
}

void TestMainWindow::locationField_fileDroppedOnIt_opensAsAnywhere()
{
    // Dropped on the field, a folder opens as anywhere in the window (M3):
    // its path is not typed in there (M14-10).
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    NavigateAndWait(window, Data(QStringLiteral("作品A")));
    ShowWithFocusInList(window);
    auto* location = window.findChild<QLineEdit*>(QStringLiteral("locationEdit"));
    const QString folder = Data(QStringLiteral("作品A/第1話"));
    QMimeData data;
    data.setUrls({QUrl::fromLocalFile(folder)});
    data.setText(QDir::toNativeSeparators(folder));
    const QPointF pos = location->rect().center();
    QDragEnterEvent enter(pos, Qt::CopyAction, &data, Qt::LeftButton, Qt::NoModifier);
    enter.setAccepted(false);
    QApplication::sendEvent(location, &enter);
    QVERIFY(enter.isAccepted());
    QSignalSpy ready(&window.GetNavigator(), &ContentNavigator::ItemsReady);
    QDropEvent drop(pos, Qt::CopyAction, &data, Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(location, &drop);
    QVERIFY(ready.wait());
    QCOMPARE(window.GetNavigator().GetLocation().host, folder);
    QCOMPARE(location->text(), QDir::toNativeSeparators(folder));
    QVERIFY(!location->isModified());
}

void TestMainWindow::settingsAction_isInTheFileMenuWithCtrlComma()
{
    MainWindow window(*settings_, paths_);
    QAction* settings = Action(window, "action_global_settings");
    QVERIFY(settings != nullptr);
    QVERIFY(window.findChild<QMenu*>(QStringLiteral("menuFile"))->actions().contains(settings));
    QCOMPARE(settings->shortcut(), QKeySequence(Qt::CTRL | Qt::Key_Comma));
}

void TestMainWindow::applySettings_fontSize_appliesToTheWholeInterface()
{
    // With the theme, a style sheet, as the program runs: the menus, the
    // location field and the status bar kept their size under it (M6-01).
    ApplyTheme(ThemePreference::Dark);
    MainWindow window(*settings_, paths_);
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    const ThumbnailPanel* panel = window.findChild<ThumbnailPanel*>();
    const int height = panel->GetCellSize().height();
    settings_->SetFontSize(24);
    window.ApplySettings();
    QTRY_VERIFY(panel->GetCellSize().height() > height);  // the names are taller
    for (const QWidget* widget : std::initializer_list<const QWidget*>{
             &window, window.menuBar(),
             window.findChild<QLineEdit*>(QStringLiteral("locationEdit")),
             window.findChild<QLabel*>(QStringLiteral("itemCountLabel")), window.statusBar()}) {
        QTRY_COMPARE(widget->font().pointSize(), 24);
    }
    settings_->SetFontSize(0);  // back to the system's, for the other tests
    window.ApplySettings();
    QTRY_COMPARE(panel->GetCellSize().height(), height);
}

void TestMainWindow::settingsDialog_fontSize_appliesWhenItCloses()
{
    // Chosen in the dialog, the size of the interface waits until it is
    // closed: the dialog does not grow while the size is being chosen (M6-02).
    ApplyTheme(ThemePreference::Dark);
    MainWindow window(*settings_, paths_);
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    const int size = window.menuBar()->font().pointSize();
    int size_while_open = 0;
    bool found = false;
    QTimer::singleShot(0, &window, [&window, &size_while_open, &found] {
        QPointer<QWidget> dialog = QApplication::activeModalWidget();
        auto* font =
            dialog ? dialog->findChild<QComboBox*>(QStringLiteral("fontSizeCombo")) : nullptr;
        found = font != nullptr;
        if (found) {
            font->setCurrentIndex(font->findData(24));  // as if chosen (M16)
            size_while_open = window.menuBar()->font().pointSize();
        }
        if (dialog) {
            dialog->close();
        }
    });
    Action(window, "action_global_settings")->trigger();  // returns when closed
    QVERIFY(found);
    QCOMPARE(settings_->GetFontSize(), 24);
    QCOMPARE(size_while_open, size);
    QTRY_COMPARE(window.menuBar()->font().pointSize(), 24);
    settings_->SetFontSize(0);  // back to the system's, for the other tests
    window.ApplySettings();
}

void TestMainWindow::settingsDialog_languageChanged_asksToRestart()
{
    // It applies after a restart (M6.5-01): asked once the dialog closes.
    RestartAnswering window(*settings_, paths_);
    window.answer = true;
    QSignalSpy restart(&window, &MainWindow::RestartRequested);
    ChangeSettings(window, SwitchLanguage);
    QCOMPARE(window.asked, (QList<QStringList>{{QStringLiteral("Language")}}));
    QCOMPARE(restart.count(), 1);
}

void TestMainWindow::settingsDialog_languageToTheSystemsRunning_isNotAskedToRestart()
{
    // M33: from Traditional Chinese to the system's, which is Traditional
    // Chinese: the interface stays, nothing to restart for.
    settings_->SetLanguage(QStringLiteral("zh-TW"));
    RestartAnswering window(*settings_, paths_);
    window.answer = true;
    QSignalSpy restart(&window, &MainWindow::RestartRequested);
    ChangeSettings(window, [](QWidget& dialog) {
        auto* language = dialog.findChild<QComboBox*>(QStringLiteral("languageCombo"));
        QVERIFY(language != nullptr);
        language->setCurrentIndex(language->findData(QStringLiteral("system")));
    });
    QCOMPARE(settings_->GetLanguage(), QStringLiteral("system"));
    QVERIFY(window.asked.isEmpty());
    QCOMPARE(restart.count(), 0);
}

void TestMainWindow::settingsDialog_restartLater_isNotAskedAgainWithoutAChange()
{
    RestartAnswering window(*settings_, paths_);
    QSignalSpy restart(&window, &MainWindow::RestartRequested);
    ChangeSettings(window, SwitchLanguage);
    QCOMPARE(window.asked.size(), 1);
    QCOMPARE(restart.count(), 0);             // later
    ChangeSettings(window, [](QWidget&) {});  // nothing changed this time
    QCOMPARE(window.asked.size(), 1);
}

void TestMainWindow::settingsDialog_changedAndBack_doesNotAsk()
{
    RestartAnswering window(*settings_, paths_);
    ChangeSettings(window, [](QWidget& dialog) {
        SwitchLanguage(dialog);
        SwitchLanguage(dialog);  // back to the language running
    });
    QVERIFY(window.asked.isEmpty());
}

void TestMainWindow::settingsDialog_logFilesToo_areNamedWithTheLanguage()
{
    // All that waits for a restart is named.
    RestartAnswering window(*settings_, paths_);
    ChangeSettings(window, [](QWidget& dialog) {
        SwitchLanguage(dialog);
        auto* logs = dialog.findChild<QSlider*>(QStringLiteral("maxLogFilesSlider"));
        QVERIFY(logs != nullptr);
        logs->setValue(logs->value() == 0 ? 1 : 0);
    });
    QCOMPARE(window.asked,
             (QList<QStringList>{{QStringLiteral("Language"), QStringLiteral("Log files kept")}}));
}

void TestMainWindow::applySettings_advanced_reachTheSchedulerServiceAndLoader()
{
    MainWindow window(*settings_, paths_);
    // The decoding memory budget from the start (M18.5).
    QCOMPARE(window.GetScheduler().GetMemoryBudget(), qint64(128) << 20);
    settings_->SetReadThreadCount(1);
    settings_->SetThreadCount(3);
    settings_->SetDecodeMemoryLimitMb(256);
    settings_->SetThumbnailMemoryLimitMb(64);
    settings_->SetMaxImageMegapixels(20);
    window.ApplySettings();
    QCOMPARE(window.GetScheduler().GetThreadCount(TaskScheduler::Lane::Read), 1);
    QCOMPARE(window.GetScheduler().GetThreadCount(TaskScheduler::Lane::Decode), 3);
    QCOMPARE(window.GetScheduler().GetMemoryBudget(), qint64(256) << 20);
    QCOMPARE(window.GetThumbnailService().GetMaxCacheBytes(), qint64(64) << 20);
    QCOMPARE(window.GetImageLoader().GetMaxPixels(), qint64(20'000'000));
}

void TestMainWindow::applySettings_archiveMemoryLimit_reachesTheSolidArchiveCache()
{
    // docs/milestones/M18.5-memory.md, 工作項目 5: the solid archives' cache,
    // the program's one, from the start and when the settings change.
    settings_->SetArchiveMemoryLimitMb(512);
    {
        MainWindow window(*settings_, paths_);
        QCOMPARE(ArchiveDataCache::Instance().GetMaxBytes(), qint64(512) << 20);
        settings_->SetArchiveMemoryLimitMb(1024);
        window.ApplySettings();
        QCOMPARE(ArchiveDataCache::Instance().GetMaxBytes(), qint64(1024) << 20);
    }
    ArchiveDataCache::Instance().SetMaxBytes(ArchiveDataCache::kDefaultMaxBytes);
}

void TestMainWindow::applySettings_useTrashOff_renamesDelete()
{
    MainWindow window(*settings_, paths_);
    settings_->SetUseTrash(false);
    window.ApplySettings();
    QCOMPARE(Action(window, "action_global_move_to_trash")->text(), QStringLiteral("&Delete"));
}

void TestMainWindow::applySettings_thumbnailSizeAndNames_followTheSettings()
{
    MainWindow window(*settings_, paths_);
    settings_->SetThumbnailSize(128);
    settings_->SetShowFilenames(false);
    window.ApplySettings();
    const ThumbnailPanel* panel = window.findChild<ThumbnailPanel*>();
    QCOMPARE(panel->GetThumbnailSize(), 128);
    QVERIFY(Action(window, "actionThumbnailSize128")->isChecked());
    QVERIFY(!Action(window, "actionShowFilenames")->isChecked());
    QCOMPARE(panel->GetCellSize().height(), panel->GetCellSize().width());
}

void TestMainWindow::applySettings_filenameFontSize_appliesAtOnce()
{
    MainWindow window(*settings_, paths_);
    const ThumbnailPanel* panel = window.findChild<ThumbnailPanel*>();
    const int height = panel->GetCellSize().height();
    settings_->SetFilenameFontSize(window.font().pointSize() * 3);
    window.ApplySettings();
    QVERIFY(panel->GetCellSize().height() > height);
    settings_->SetFilenameFontSize(0);
    window.ApplySettings();
    QCOMPARE(panel->GetCellSize().height(), height);
}

void TestMainWindow::bringToFront_minimized_isRestoredAndActive()
{
    // Another start handed its paths over: the window comes back.
    MainWindow window(*settings_, paths_);
    window.showMinimized();
    QTRY_VERIFY(window.isMinimized());
    window.BringToFront();
    QTRY_VERIFY(!window.isMinimized());
    QTRY_VERIFY(window.isActiveWindow());
}

void TestMainWindow::navigationActions_afterNavigating_followTheHistory()
{
    MainWindow window(*settings_, paths_);
    QAction* back = Action(window, "action_global_go_back");
    QAction* forward = Action(window, "action_global_go_forward");
    QAction* up = Action(window, "action_global_go_up");
    QAction* refresh = Action(window, "action_global_refresh");
    QVERIFY(!back->isEnabled());
    QVERIFY(!forward->isEnabled());
    QVERIFY(!up->isEnabled());
    QVERIFY(!refresh->isEnabled());

    NavigateAndWait(window, Data(QStringLiteral("作品A")));
    NavigateAndWait(window, Data(QStringLiteral("作品A/第1話")));
    QVERIFY(back->isEnabled());
    QVERIFY(!forward->isEnabled());
    QVERIFY(up->isEnabled());
    QVERIFY(refresh->isEnabled());

    QSignalSpy ready(&window.GetNavigator(), &ContentNavigator::ItemsReady);
    back->trigger();
    QVERIFY(ready.wait());
    QCOMPARE(window.GetNavigator().GetLocation().host, Data(QStringLiteral("作品A")));
    QVERIFY(forward->isEnabled());
}

void TestMainWindow::activate_folder_entersIt()
{
    MainWindow window(*settings_, paths_);
    NavigateAndWait(window, Data(QStringLiteral("作品A")));
    QListView* list = List(window);
    list->setCurrentIndex(list->model()->index(0, 0));  // 第1話
    QSignalSpy ready(&window.GetNavigator(), &ContentNavigator::ItemsReady);
    ShowWithFocusInList(window);
    QTest::keyClick(list, Qt::Key_Return);
    QVERIFY(ready.wait());
    QCOMPARE(window.GetNavigator().GetLocation().host, Data(QStringLiteral("作品A/第1話")));
}

void TestMainWindow::activate_archive_entersIt()
{
    // Entered as a folder is (M9). The test data's archive is no archive at
    // all: it is entered, and says why it cannot be opened.
    MainWindow window(*settings_, paths_);
    NavigateAndWait(window, Data(QStringLiteral("作品A")));
    QListView* list = List(window);
    list->setCurrentIndex(list->model()->index(1, 0));  // 第2卷.zip
    ShowWithFocusInList(window);
    QSignalSpy ready(&window.GetNavigator(), &ContentNavigator::ItemsReady);
    QTest::keyClick(list, Qt::Key_Return);
    QVERIFY(ready.wait());
    QCOMPARE(window.GetNavigator().GetLocation(),
             (VfsPath{Data(QStringLiteral("作品A/第2卷.zip")), QString()}));
    QCOMPARE(ErrorTitle(window), QStringLiteral("Cannot open this archive"));
}

void TestMainWindow::navigate_archive_isTheOneBeingRead()
{
    // docs/milestones/M18.5-memory.md, 工作項目 4: the archive the location
    // is in is the one being read, which alone keeps its decompressor
    // between reads; in a folder, none is (the covers let go of theirs).
    MainWindow window(*settings_, paths_);
    const QString archive = Data(QStringLiteral("作品A/第2卷.zip"));
    NavigateAndWait(window, archive);
    QCOMPARE(window.GetArchiveBackend().GetReading(), archive);
    NavigateAndWait(window, Data(QStringLiteral("作品A")));
    QCOMPARE(window.GetArchiveBackend().GetReading(), Data(QStringLiteral("作品A")));
}

void TestMainWindow::navigate_compressedTar_listedAsTheOneBeingRead()
{
    // Marked as being read when its listing starts, before the backend is
    // asked (docs/milestones/M24-core-fixes.md): the listing, which
    // decompresses it, takes no turn among the other archives and keeps what
    // it decompressed. This connection comes after the window's.
    const QString tar = Data(QStringLiteral("pages.tar.gz"));
    QVERIFY(QFile::copy(QStringLiteral(TSUZUKU_SOURCE_DIR "/tests/archives/pages.tar.gz"), tar));
    MainWindow window(*settings_, paths_);
    QStringList reading;  // when each listing started
    connect(&window.GetNavigator(), &ContentNavigator::ListingStarts, this,
            [&window, &reading] { reading << window.GetArchiveBackend().GetReading(); });
    NavigateAndWait(window, tar);
    QCOMPARE(reading, QStringList{tar});
    QCOMPARE(window.GetArchiveBackend().GetPeakOtherReads(), 0);
}

void TestMainWindow::EnterPreviewAt(MainWindow& window, int row)
{
    NavigateAndWait(window, Data(QStringLiteral("作品A")));
    ShowWithFocusInList(window);
    List(window)->setCurrentIndex(List(window)->model()->index(row, 0));
    QTest::keyClick(List(window), Qt::Key_Return);
    QVERIFY(window.IsPreviewMode());
}

void TestMainWindow::activate_image_showsItInThePreviewMode()
{
    // The test images are not real images: the page shows that it failed.
    MainWindow window(*settings_, paths_);
    EnterPreviewAt(window, 2);  // 001.jpg
    PreviewPanel* preview = Preview(window);
    QVERIFY(preview->isVisible());
    QVERIFY(!IsShowingList(window));
    QCOMPARE(preview->GetPagePath().host, Data(QStringLiteral("作品A/001.jpg")));
    QCOMPARE(preview->GetPageIndex(), 0);
    QCOMPARE(preview->GetPageCount(), 2);
    QVERIFY(QApplication::focusWidget() == preview);  // the keys go to the page
    QCOMPARE(window.findChild<QLineEdit*>(QStringLiteral("locationEdit"))->text(),
             QDir::toNativeSeparators(Data(QStringLiteral("作品A/001.jpg"))));
}

void TestMainWindow::previewMode_leaving_returnsToTheThumbnailsWithTheImageSelected_data()
{
    QTest::addColumn<int>("key");
    QTest::addColumn<int>("modifiers");
    QTest::newRow("Esc") << int(Qt::Key_Escape) << int(Qt::NoModifier);
    QTest::newRow("Backspace (up)") << int(Qt::Key_Backspace) << int(Qt::NoModifier);
    QTest::newRow("Alt+Left (back)") << int(Qt::Key_Left) << int(Qt::AltModifier);
    QTest::newRow("1 (thumbnail mode)") << int(Qt::Key_1) << int(Qt::NoModifier);
}

void TestMainWindow::previewMode_leaving_returnsToTheThumbnailsWithTheImageSelected()
{
    QFETCH(int, key);
    QFETCH(int, modifiers);
    MainWindow window(*settings_, paths_);
    EnterPreviewAt(window, 3);  // 002.jpg
    QTest::keyClick(Preview(window), Qt::Key(key), Qt::KeyboardModifiers(modifiers));
    QVERIFY(!window.IsPreviewMode());
    QVERIFY(IsShowingList(window));
    QCOMPARE(window.GetNavigator().GetLocation().host, Data(QStringLiteral("作品A")));
    QCOMPARE(window.findChild<ThumbnailPanel*>()->GetCurrentNode()->name,
             QStringLiteral("002.jpg"));
    QVERIFY(QApplication::focusWidget() == List(window));
    QVERIFY(Preview(window)->GetPagePath().host.isEmpty());  // the page is let go
    QCOMPARE(window.findChild<QLineEdit*>(QStringLiteral("locationEdit"))->text(),
             QDir::toNativeSeparators(Data(QStringLiteral("作品A"))));
}

void TestMainWindow::previewMode_leavingAPageInAnArchive_selectsIt()
{
    // As in a folder: the page seen last is selected in the thumbnails.
    const QString zip = Data(QStringLiteral("第01卷.zip"));
    QFile file(zip);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write(test::WriteZip({test::ZipEntry{.name = "001.jpg", .data = "1"},
                               test::ZipEntry{.name = "002.jpg", .data = "2"},
                               test::ZipEntry{.name = "003.jpg", .data = "3"}}));
    file.close();
    MainWindow window(*settings_, paths_);
    OpenAndWait(window, {zip + QStringLiteral("/002.jpg")});
    QVERIFY(window.IsPreviewMode());
    Preview(window)->NextPage();
    QTRY_COMPARE(Preview(window)->GetPagePath(), (VfsPath{zip, QStringLiteral("003.jpg")}));
    // Esc is a shortcut since M26: the window shown and active, the focus in
    // the view.
    window.show();
    QVERIFY(QTest::qWaitForWindowActive(&window));
    Preview(window)->setFocus();
    QTest::keyClick(Preview(window), Qt::Key_Escape);
    QVERIFY(!window.IsPreviewMode());
    QCOMPARE(window.findChild<ThumbnailPanel*>()->GetCurrentNode()->path,
             (VfsPath{zip, QStringLiteral("003.jpg")}));
}

void TestMainWindow::thumbnailMode_altArrows_goToEveryFolderBesideIt()
{
    // docs/milestones/M9.5-keyboard.md: as in a file manager, every folder
    // and archive beside it, with images or not; at the ends, the status bar
    // says so. The keys go where the focus is: on the message of an empty
    // folder or of an archive that cannot be opened too. Alt+Down and Alt+Up
    // since M26.5 (M26.5-02; Ctrl+Right and Ctrl+Left before).
    const QString series = Data(QStringLiteral("系列"));
    CreateImages(series + QStringLiteral("/第1卷"), {QStringLiteral("001.png")});
    QVERIFY(QDir().mkpath(series + QStringLiteral("/第2卷")));
    QFile archive(series + QStringLiteral("/第3卷.zip"));
    QVERIFY(archive.open(QIODevice::WriteOnly));
    archive.write("not an archive");
    archive.close();
    MainWindow window(*settings_, paths_);
    NavigateAndWait(window, series + QStringLiteral("/第1卷"));
    ShowWithFocusInList(window);
    const auto press = [](Qt::Key key) {
        QVERIFY(QApplication::focusWidget() != nullptr);
        QTest::keyClick(QApplication::focusWidget(), key, Qt::AltModifier);
    };
    QSignalSpy ready(&window.GetNavigator(), &ContentNavigator::ItemsReady);
    for (const QString& volume : {QStringLiteral("/第2卷"), QStringLiteral("/第3卷.zip")}) {
        press(Qt::Key_Down);
        QVERIFY(ready.wait());
        QCOMPARE(window.GetNavigator().GetLocation().host, series + volume);
    }
    press(Qt::Key_Down);
    QTRY_COMPARE(Toasts(window), QStringList{QStringLiteral("This is the last folder")});
    QCOMPARE(window.GetNavigator().GetLocation().host, series + QStringLiteral("/第3卷.zip"));
    press(Qt::Key_Up);
    QVERIFY(ready.wait());
    QCOMPARE(window.GetNavigator().GetLocation().host, series + QStringLiteral("/第2卷"));
    QVERIFY(!window.IsPreviewMode());
}

void TestMainWindow::thumbnailMode_ctrlArrowsInTheLocationField_moveTheCursor()
{
    // Typing a path, Ctrl+arrows move the cursor by words, as anywhere.
    MainWindow window(*settings_, paths_);
    NavigateAndWait(window, Data(QStringLiteral("作品A")));
    ShowWithFocusInList(window);
    auto* location = window.findChild<QLineEdit*>(QStringLiteral("locationEdit"));
    location->setFocus();
    QVERIFY(location->hasFocus());
    location->setCursorPosition(int(location->text().size()));
    QTest::keyClick(location, Qt::Key_Left, Qt::ControlModifier);
    QVERIFY(location->cursorPosition() < location->text().size());
    QVERIFY(!window.GetNavigator().IsFindingFolder());
    QCOMPARE(window.GetNavigator().GetLocation().host, Data(QStringLiteral("作品A")));
}

void TestMainWindow::toasts_lastFolderHint_keepsTheStatusBarAndGoesWithTheFolder()
{
    // M9.5-01: the hint at the ends covered the item counts of the status bar
    // for 5 s, also in the folders gone to meanwhile. Now a toast at the
    // bottom-right of the thumbnails: the counts stay, and it goes with the
    // folder it was about.
    const QString series = Data(QStringLiteral("系列"));
    CreateImages(series + QStringLiteral("/第1卷"), {QStringLiteral("001.png")});
    CreateImages(series + QStringLiteral("/第2卷"),
                 {QStringLiteral("001.png"), QStringLiteral("002.png")});
    MainWindow window(*settings_, paths_);
    NavigateAndWait(window, series + QStringLiteral("/第2卷"));
    ShowWithFocusInList(window);
    const auto* counts = window.findChild<QLabel*>(QStringLiteral("itemCountLabel"));
    QTest::keyClick(QApplication::focusWidget(), Qt::Key_Down, Qt::AltModifier);
    QTRY_COMPARE(Toasts(window), QStringList{QStringLiteral("This is the last folder")});
    QVERIFY(window.statusBar()->currentMessage().isEmpty());
    QVERIFY(counts->isVisible());
    QCOMPARE(counts->text(), QStringLiteral("2 images"));
    const QWidget* toast = window.findChild<ToastStack*>()->GetToasts().first();
    const QRect views = window.findChild<QWidget*>(QStringLiteral("views"))->geometry();
    QVERIFY(views.contains(toast->geometry()));
    QVERIFY(views.right() - toast->geometry().right() < 40);
    QVERIFY(views.bottom() - toast->geometry().bottom() < 40);

    QSignalSpy ready(&window.GetNavigator(), &ContentNavigator::ItemsReady);
    QTest::keyClick(QApplication::focusWidget(), Qt::Key_Up, Qt::AltModifier);
    QVERIFY(ready.wait());
    QVERIFY(Toasts(window).isEmpty());
    QVERIFY(counts->isVisible());
    QCOMPARE(counts->text(), QStringLiteral("1 image"));
}

void TestMainWindow::toasts_previewMode_showTheFolderGoneToAndTheEnds()
{
    // The page's notices are toasts too (docs/milestones/M9.5-keyboard.md,
    // 圖 4): the name of the folder gone to, the ends; at the bottom-right of
    // the page, once each.
    const QString series = Data(QStringLiteral("系列"));
    CreateImages(series + QStringLiteral("/第1卷"), {QStringLiteral("001.png")});
    CreateImages(series + QStringLiteral("/第2卷"), {QStringLiteral("001.png")});
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    EnterPreviewIn(window, series + QStringLiteral("/第1卷"), 0);
    QSignalSpy ready(&window.GetNavigator(), &ContentNavigator::ItemsReady);
    QTest::keyClick(Preview(window), Qt::Key_Down, Qt::AltModifier);
    QVERIFY(ready.wait());
    QTRY_VERIFY2(Toasts(window).contains(QStringLiteral("第2卷")),
                 qPrintable(Toasts(window).join(u'|')));
    QTest::keyClick(Preview(window), Qt::Key_Down, Qt::AltModifier);
    QTRY_VERIFY(Toasts(window).contains(QStringLiteral("This is the last folder")));
    QCOMPARE(Toasts(window).count(QStringLiteral("This is the last folder")), 1);
    QVERIFY(window.IsPreviewMode());
    const QWidget* toast = window.findChild<ToastStack*>()->GetToasts().last();
    const QRect views = window.findChild<QWidget*>(QStringLiteral("views"))->geometry();
    QVERIFY(views.contains(toast->geometry()));
    QVERIFY(views.right() - toast->geometry().right() < 40);
    QVERIFY(views.bottom() - toast->geometry().bottom() < 40);
}

void TestMainWindow::toasts_fileOperationGoingOn_givesWayToWhatCameOfIt()
{
    // "Copying…" is in the way once it is over, as the status bar's message
    // was replaced: the next of the file operations' takes its place.
    MainWindow window(*settings_, paths_);
    FileActions* actions = &window.GetFileActions();
    emit actions->ProgressMessage(QStringLiteral("Copying \"a.png\"…"));
    QCOMPARE(Toasts(window), QStringList{QStringLiteral("Copying \"a.png\"…")});
    emit actions->ProgressMessage(QStringLiteral("Copying \"b.png\"…"));
    QCOMPARE(Toasts(window), QStringList{QStringLiteral("Copying \"b.png\"…")});
    emit actions->StatusMessage(QStringLiteral("Copied \"b.png\""));
    QCOMPARE(Toasts(window), QStringList{QStringLiteral("Copied \"b.png\"")});
    emit actions->StatusMessage(QStringLiteral("Cut \"c.png\""));  // other hints stack
    QCOMPARE(Toasts(window),
             (QStringList{QStringLiteral("Copied \"b.png\""), QStringLiteral("Cut \"c.png\"")}));
}

void TestMainWindow::toasts_sliderThumbnails_doNotCoverThem()
{
    // The thumbnails over the bottom of the page (the keys or a drag) are
    // raised: the toasts at the bottom-right stay on top of them.
    const QString album = Data(QStringLiteral("畫冊"));
    CreateImages(album, {QStringLiteral("001.png"), QStringLiteral("002.png"),
                         QStringLiteral("003.png"), QStringLiteral("004.png")});
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    EnterPreviewIn(window, album, 0);
    window.ShowSettingsResetNotice(QStringLiteral("C:/data/settings.json.bad-20261120-101010"));
    QTest::keyClick(Preview(window), Qt::Key_G, Qt::ControlModifier);
    QVERIFY(SliderThumbnails(window)->isVisible());
    QWidget* toast = window.findChild<ToastStack*>()->GetToasts().first();
    const QObjectList& siblings = toast->parentWidget()->children();
    QCOMPARE(SliderThumbnails(window)->parentWidget(), toast->parentWidget());
    QVERIFY(siblings.indexOf(toast) > siblings.indexOf(SliderThumbnails(window)));
}

void TestMainWindow::loadingIndicator_previewMode_atTheBottomLeftOverTheSliderThumbnails()
{
    // docs/milestones/M16.5-loading-and-reading-animation.md, 載入提示: one
    // for the window, at the bottom left of the content (above the page
    // slider), as the toasts are at its bottom right; over the thumbnails of
    // the slider, as the toasts are.
    const QString album = Data(QStringLiteral("畫冊"));
    CreateImages(album, {QStringLiteral("001.png"), QStringLiteral("002.png"),
                         QStringLiteral("003.png"), QStringLiteral("004.png")});
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    EnterPreviewIn(window, album, 0);
    QCOMPARE(window.findChildren<LoadingIndicator*>().size(), 1);
    LoadingIndicator& indicator = window.GetLoadingIndicator();
    indicator.SetWaiting(LoadingIndicator::Wait::Animation, true);  // shown at once
    QVERIFY(indicator.isVisible());
    const QWidget* views = window.findChild<QWidget*>(QStringLiteral("views"));
    QCOMPARE(indicator.parentWidget(), views->parentWidget());
    QCOMPARE(indicator.geometry().left(), views->geometry().left() + 12);
    QCOMPARE(indicator.geometry().bottom(), views->geometry().bottom() - 12);
    // Above the slider, both in the window's coordinates (code review).
    QVERIFY(indicator.mapTo(&window, QPoint(0, indicator.height())).y() <=
            Slider(window)->mapTo(&window, QPoint()).y());
    QTest::keyClick(Preview(window), Qt::Key_G, Qt::ControlModifier);
    QVERIFY(SliderThumbnails(window)->isVisible());
    const QObjectList& siblings = indicator.parentWidget()->children();
    QCOMPARE(SliderThumbnails(window)->parentWidget(), indicator.parentWidget());
    QVERIFY(siblings.indexOf(&indicator) > siblings.indexOf(SliderThumbnails(window)));
}

void TestMainWindow::loadingIndicator_folderListed_waitsUntilItIsListed()
{
    // docs/milestones/M16.5-loading-and-reading-animation.md, 載入提示: the
    // listing of a folder is waited for, in every mode.
    const QString album = Data(QStringLiteral("畫冊"));
    CreateImages(album, {QStringLiteral("001.png")});
    MainWindow window(*settings_, paths_);
    const LoadingIndicator& indicator = window.GetLoadingIndicator();
    QSignalSpy ready(&window.GetNavigator(), &ContentNavigator::ItemsReady);
    window.GetNavigator().Navigate(VfsPath{album, QString()});
    QVERIFY(indicator.IsWaiting(LoadingIndicator::Wait::Navigation));
    QVERIFY(ready.wait());
    QVERIFY(!indicator.IsWaiting());
}

void TestMainWindow::loadingIndicator_pagesOfEachMode_waitUntilShown()
{
    // The pages of the mode shown, also after a switch (M16's view as it was
    // stays meanwhile); none once back in the thumbnails.
    const QString album = Data(QStringLiteral("畫冊"));
    CreateImages(album, {QStringLiteral("001.png"), QStringLiteral("002.png")});
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    const LoadingIndicator& indicator = window.GetLoadingIndicator();
    NavigateAndWait(window, album);
    ShowWithFocusInList(window);
    List(window)->setCurrentIndex(List(window)->model()->index(0, 0));
    QSignalSpy shown(Preview(window), &PreviewPanel::PageShown);
    QTest::keyClick(List(window), Qt::Key_Return);
    QVERIFY(window.IsPreviewMode());
    QVERIFY(Preview(window)->IsLoading());
    QVERIFY(indicator.IsWaiting(LoadingIndicator::Wait::Page));
    QVERIFY(shown.wait());
    QVERIFY(!indicator.IsWaiting(LoadingIndicator::Wait::Page));
    QTest::keyClick(Preview(window), Qt::Key_3);  // the reading mode
    QVERIFY(window.IsReadingMode());
    QCOMPARE(indicator.IsWaiting(LoadingIndicator::Wait::Page), Reading(window)->IsLoading());
    QTRY_VERIFY(!Reading(window)->IsLoading());
    QVERIFY(!indicator.IsWaiting(LoadingIndicator::Wait::Page));
    QTest::keyClick(Reading(window), Qt::Key_Escape);  // the thumbnails
    QVERIFY(!window.IsPreviewMode() && !window.IsReadingMode());
    QVERIFY(!indicator.IsWaiting(LoadingIndicator::Wait::Page));
}

void TestMainWindow::loadingIndicator_fileOperation_waitsWhileItRuns()
{
    // A copy, move, deletion or undoing running in the background; its
    // toasts and progress dialog as before.
    MainWindow window(*settings_, paths_);
    const LoadingIndicator& indicator = window.GetLoadingIndicator();
    FileActions* actions = &window.GetFileActions();
    emit actions->BusyChanged(true);
    QVERIFY(indicator.IsWaiting(LoadingIndicator::Wait::FileOperation));
    emit actions->BusyChanged(false);
    QVERIFY(!indicator.IsWaiting());
}

void TestMainWindow::loadingIndicator_narrowWindow_toastsRightOfIt()
{
    // Narrow: the toasts as wide as the content would cover the indicator,
    // or be covered (code review). They keep its corner.
    MainWindow window(*settings_, paths_);
    window.resize(400, 400);
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    FileActions* actions = &window.GetFileActions();
    emit actions->ProgressMessage(QStringLiteral("Copying \"%1\"…").arg(QString(120, u'a')));
    LoadingIndicator& indicator = window.GetLoadingIndicator();
    indicator.SetWaiting(LoadingIndicator::Wait::Animation, true);  // shown at once
    const QWidget* toast = window.findChild<ToastStack*>()->GetToasts().first();
    QVERIFY2(toast->geometry().left() > indicator.geometry().right(),
             qPrintable(QStringLiteral("%1 %2").arg(toast->x()).arg(indicator.geometry().right())));
}

void TestMainWindow::readingMode_animation_toolBarStatusBarAndMenuOfItsOwn()
{
    // docs/milestones/M16.5-loading-and-reading-animation.md, 閱讀模式的動畫
    // (圖 2): the preview mode's controls, on the animation playing; the
    // reading mode's own menu.
    const QString album = Data(QStringLiteral("動畫"));
    CreateAnimation(album);
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    EnterReadingIn(window, album, 0);
    ReadingPanel* reading = Reading(window);
    QTRY_VERIFY(reading->IsAnimated());
    auto* play = window.findChild<QToolButton*>(QStringLiteral("animationButton"));
    QVERIFY(play);
    QTRY_VERIFY(play->isVisible());
    QCOMPARE(play->defaultAction(), reading->GetAction(KeyAction::ToggleAnimation));
    // Autoplay and loop too: their tooltips with the reading mode's keys
    // (code review).
    auto* autoplay = window.findChild<QToolButton*>(QStringLiteral("animationAutoplayButton"));
    auto* loop = window.findChild<QToolButton*>(QStringLiteral("animationLoopButton"));
    QCOMPARE(autoplay->defaultAction(), reading->GetAction(KeyAction::ToggleAnimationAutoplay));
    QCOMPARE(loop->defaultAction(), reading->GetAction(KeyAction::ToggleAnimationLoop));
    auto* frame = window.findChild<QLabel*>(QStringLiteral("animationFrameLabel"));
    QVERIFY(frame->isVisible());
    QVERIFY2(frame->text().endsWith(QStringLiteral(" / 5")), qPrintable(frame->text()));
    // Its menu, not the preview mode's.
    auto* menu = window.findChild<QMenu*>(QStringLiteral("menuReadingAnimation"));
    QVERIFY(menu);
    QVERIFY(menu->menuAction()->isVisible());
    QVERIFY(!window.findChild<QMenu*>(QStringLiteral("menuAnimation"))->menuAction()->isVisible());
    QVERIFY(menu->actions().contains(reading->GetAction(KeyAction::ToggleAnimation)));
    for (const QAction* item : menu->actions()) {  // named, as the preview mode's (code review)
        QVERIFY2(item->isSeparator() || !item->text().isEmpty(), qPrintable(item->objectName()));
    }
    // The button plays and pauses the reading mode's.
    QTRY_VERIFY(reading->GetAnimation().IsPlaying());
    play->click();
    QVERIFY(!reading->GetAnimation().IsPlaying());
    // Back in the preview mode: its own again.
    QTest::keyClick(reading, Qt::Key_2);
    QVERIFY(window.IsPreviewMode());
    QCOMPARE(play->defaultAction(), Preview(window)->GetAction(KeyAction::ToggleAnimation));
    QCOMPARE(autoplay->defaultAction(), Preview(window)->GetAnimationAutoplayAction());
    QCOMPARE(loop->defaultAction(), Preview(window)->GetAnimationLoopAction());
}

void TestMainWindow::readingMode_animationSpeedOrAutoplay_sharedWithThePreviewMode()
{
    // One setting for both modes (動畫 tab): chosen in the reading mode, saved
    // and the preview mode's too; and the other way round.
    const QString album = Data(QStringLiteral("動畫"));
    CreateAnimation(album);
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    EnterReadingIn(window, album, 0);
    ReadingPanel* reading = Reading(window);
    reading->GetAction(KeyAction::SpeedUpAnimation)->trigger();
    QCOMPARE(settings_->GetPreviewAnimationSpeed(), 1.25);
    QCOMPARE(Preview(window)->GetAnimationSpeed(), 1.25);
    reading->GetAction(KeyAction::ToggleAnimationAutoplay)->trigger();
    QVERIFY(!settings_->GetPreviewAnimationAutoplay());
    QVERIFY(!Preview(window)->GetAnimationAutoplay());
    QVERIFY(!Preview(window)->GetAnimationAutoplayAction()->isChecked());  // its button
    Preview(window)->GetAnimationLoopAction()->trigger();                  // the toolbar's button
    QVERIFY(!settings_->GetPreviewAnimationLoop());
    QVERIFY(!reading->GetAnimationLoop());
}

void TestMainWindow::readingMode_animationPausedAndScrolledBack_copiesTheFrameShown()
{
    // Copied (Ctrl+Shift+C) as shown, as in the preview mode (M12): also after the
    // middle went to another page and back, the animation in view meanwhile
    // (code review: its first frame was copied then).
    settings_->SetPreviewAnimationAutoplay(false);
    const QString album = Data(QStringLiteral("動畫"));
    CreateAnimation(album);
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    EnterReadingIn(window, album, 0);
    ReadingPanel* reading = Reading(window);
    QTRY_VERIFY(reading->IsAnimated());
    AnimationPlayer& player = reading->GetAnimation();
    reading->GetAction(KeyAction::NextFrame)->trigger();
    QTRY_COMPARE(player.GetFrameIndex(), 1);
    QCOMPARE(window.GetFileActions().GetPreviewFrame(), 1);
    // The middle just below it, on the still page: it stays in view, open.
    const ReadingLayout& layout = reading->GetLayout();
    const qint64 view = reading->viewport()->height();
    const qint64 bottom = layout.GetPageTop(0) + layout.GetPageHeight(0);
    reading->SetScroll(bottom - view / 2 + 10);
    QTRY_COMPARE(reading->GetCurrentPage(), 1);
    QCOMPARE(reading->GetAnimationPage(), 0);
    reading->SetScroll(0);
    QTRY_COMPARE(reading->GetCurrentPage(), 0);
    QCOMPARE(player.GetFrameIndex(), 1);
    QCOMPARE(window.GetFileActions().GetPreviewFrame(), 1);
}

void TestMainWindow::readingMode_contextMenuWhileAnAnimationPlays_hasPlayOrPause()
{
    // As the preview mode's on an animation (M12, 介面), for the one playing
    // (code review).
    const QString album = Data(QStringLiteral("動畫"));
    CreateAnimation(album);
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    EnterReadingIn(window, album, 0);
    ReadingPanel* reading = Reading(window);
    QTRY_VERIFY(reading->IsAnimated());
    const std::unique_ptr<QMenu> menu(window.CreateReadingContextMenu(std::nullopt));
    QVERIFY(menu->actions().contains(reading->GetAction(KeyAction::ToggleAnimation)));
}

void TestMainWindow::applySettings_animationSettings_theReadingModesToo()
{
    // The preview mode's settings (動畫 tab) are the reading mode's: when
    // the window starts and when they are applied (code review: untested).
    settings_->SetPreviewAnimationAutoplay(false);
    settings_->SetPreviewAnimationLoop(false);
    settings_->SetPreviewAnimationSpeed(2.0);
    MainWindow window(*settings_, paths_);
    ReadingPanel* reading = Reading(window);
    QVERIFY(!reading->GetAnimationAutoplay());
    QVERIFY(!reading->GetAnimationLoop());
    QCOMPARE(reading->GetAnimationSpeed(), 2.0);
    settings_->SetPreviewAnimationAutoplay(true);
    settings_->SetPreviewAnimationSpeed(0.5);
    window.ApplySettings();
    QVERIFY(reading->GetAnimationAutoplay());
    QCOMPARE(reading->GetAnimationSpeed(), 0.5);
}

void TestMainWindow::applySettings_shrinkOnly_reachesBothModes()
{
    // M27 (設計重點 1): viewer.shrink_only is the preview and reading modes',
    // when the window starts and when it is applied.
    settings_->SetShrinkOnly(true);
    MainWindow window(*settings_, paths_);
    QVERIFY(Preview(window)->IsShrinkOnly());
    QVERIFY(Reading(window)->IsShrinkOnly());
    settings_->SetShrinkOnly(false);
    window.ApplySettings();
    QVERIFY(!Preview(window)->IsShrinkOnly());
    QVERIFY(!Reading(window)->IsShrinkOnly());
}

void TestMainWindow::applySettings_autoRotation_reachesThePreviewMode()
{
    // M27 (設計重點 3): viewer.preview_mode.auto_rotate, when the window
    // starts and when it is applied; the reading mode does not turn pages.
    settings_->SetAutoRotation(AutoRotation::Clockwise);
    MainWindow window(*settings_, paths_);
    QCOMPARE(Preview(window)->GetAutoRotation(), AutoRotation::Clockwise);
    settings_->SetAutoRotation(AutoRotation::Counterclockwise);
    window.ApplySettings();
    QCOMPARE(Preview(window)->GetAutoRotation(), AutoRotation::Counterclockwise);
}

void TestMainWindow::applySettings_widePageRatio_reachesThePreviewModeInHundredths()
{
    // M27 (設計重點 4): viewer.double_page.wide_page_ratio, when the window
    // starts and when it is applied, in whole hundredths.
    settings_->SetDoublePageWidePageRatio(1.3);
    MainWindow window(*settings_, paths_);
    QCOMPARE(Preview(window)->GetPairingOptions().wide_page_percent, 130);
    settings_->SetDoublePageWidePageRatio(1.15);
    window.ApplySettings();
    QCOMPARE(Preview(window)->GetPairingOptions().wide_page_percent, 115);
    settings_->SetDoublePageWidePageRatio(2.0);
    window.ApplySettings();
    QCOMPARE(Preview(window)->GetPairingOptions().wide_page_percent, 200);
}

void TestMainWindow::applySettings_previousFolderPage_reachesBothModes()
{
    // M27-01: viewer.preview_mode.previous_folder_page is the preview and
    // reading modes', as at_last_page, when the window starts and when it is
    // applied.
    settings_->SetPreviousFolderPage(PreviousFolderPage::LastPage);
    MainWindow window(*settings_, paths_);
    QCOMPARE(Preview(window)->GetPreviousFolderPage(), PreviousFolderPage::LastPage);
    QCOMPARE(Reading(window)->GetPreviousFolderPage(), PreviousFolderPage::LastPage);
    settings_->SetPreviousFolderPage(PreviousFolderPage::FirstPage);
    window.ApplySettings();
    QCOMPARE(Preview(window)->GetPreviousFolderPage(), PreviousFolderPage::FirstPage);
    QCOMPARE(Reading(window)->GetPreviousFolderPage(), PreviousFolderPage::FirstPage);
}

void TestMainWindow::applySettings_pageBackground_reachesBothModesAndTheErrorText()
{
    // M27 (設計重點 2): viewer.background is the preview and reading modes',
    // when the window starts and when it is applied. Under the theme's style
    // sheet, why a page failed in a text colour clear on it, also after the
    // theme changed; the theme's again with the theme's background.
    ApplyTheme(ThemePreference::Dark);
    const QString album = Data(QStringLiteral("畫冊"));
    QVERIFY(QDir().mkpath(album));
    QVERIFY(QFile::copy(TestImagePath(QStringLiteral("broken/jpeg-corrupt.jpg")),
                        album + QStringLiteral("/001.jpg")));
    const PageBackground white{.kind = PageBackground::Kind::White};
    settings_->SetPageBackground(white);
    MainWindow window(*settings_, paths_);
    QCOMPARE(Preview(window)->GetPageBackground(), white);
    QCOMPARE(Reading(window)->GetPageBackground(), white);
    window.resize(800, 600);
    EnterPreviewIn(window, album, 0);
    const auto* reason = Preview(window)->findChild<QLabel*>(QStringLiteral("errorReason"));
    QVERIFY(reason != nullptr);
    QTRY_VERIFY(reason->isVisible());
    QCOMPARE(reason->palette().color(QPalette::WindowText), LightTheme().text);
    ApplyTheme(ThemePreference::Light);  // the theme's style sheet again
    ApplyTheme(ThemePreference::Dark);
    QCOMPARE(reason->palette().color(QPalette::WindowText), LightTheme().text);

    settings_->SetPageBackground(PageBackground{});
    window.ApplySettings();
    QCOMPARE(Preview(window)->GetPageBackground(), PageBackground{});
    QCOMPARE(Reading(window)->GetPageBackground(), PageBackground{});
    QCOMPARE(reason->palette().color(QPalette::WindowText), DarkTheme().text);
}

void TestMainWindow::thumbnailMode_noFolderOpen_folderItemsAreDisabled()
{
    // Before a folder is open there are no folders beside it: the items are
    // disabled, as Refresh is.
    MainWindow window(*settings_, paths_);
    auto* thumbnails = window.findChild<ThumbnailPanel*>();
    QVERIFY(!thumbnails->GetAction(KeyAction::NextFolder)->isEnabled());
    QVERIFY(!thumbnails->GetAction(KeyAction::PreviousFolder)->isEnabled());
    NavigateAndWait(window, Data(QStringLiteral("作品A")));
    QVERIFY(thumbnails->GetAction(KeyAction::NextFolder)->isEnabled());
    QVERIFY(thumbnails->GetAction(KeyAction::PreviousFolder)->isEnabled());
}

void TestMainWindow::goMenu_eachMode_hasItsFolderItems()
{
    // The Go menu: the next and previous folder in both modes, each mode's
    // own (docs/milestones/M9.5-keyboard.md, 圖 2).
    MainWindow window(*settings_, paths_);
    const QMenu* go = window.findChild<QMenu*>(QStringLiteral("menuGo"));
    const auto shown = [go](const QString& text) {
        QList<QAction*> found;
        for (QAction* action : go->actions()) {
            if (action->isVisible() && action->text() == text) {
                found << action;
            }
        }
        return found;
    };
    for (const QString& text :
         {QStringLiteral("Next F&older"), QStringLiteral("Pre&vious Folder")}) {
        QCOMPARE(shown(text).size(), 1);
        QVERIFY(qobject_cast<ThumbnailPanel*>(shown(text).first()->parent()) != nullptr);
    }
    QCOMPARE(shown(QStringLiteral("Next F&older")).first()->shortcut(),
             QKeySequence(Qt::ALT | Qt::Key_Down));
    EnterPreviewAt(window, 2);
    for (const QString& text :
         {QStringLiteral("Next F&older"), QStringLiteral("Pre&vious Folder")}) {
        QCOMPARE(shown(text).size(), 1);
        QVERIFY(qobject_cast<PreviewPanel*>(shown(text).first()->parent()) != nullptr);
    }
}

void TestMainWindow::previewMode_nextFolderWithoutImages_showsItInTheThumbnails()
{
    // Not passed over (docs/milestones/M9.5-keyboard.md, 切換資料夾的規則):
    // it has no pages, so the thumbnails show it, and say why.
    const QString series = Data(QStringLiteral("系列"));
    CreateImages(series + QStringLiteral("/第1卷"), {QStringLiteral("001.png")});
    QVERIFY(QDir().mkpath(series + QStringLiteral("/第1卷 番外")));
    QFile notes(series + QStringLiteral("/第1卷 番外/說明.txt"));
    QVERIFY(notes.open(QIODevice::WriteOnly));
    notes.close();
    MainWindow window(*settings_, paths_);
    EnterPreviewIn(window, series + QStringLiteral("/第1卷"), 0);
    QSignalSpy ready(&window.GetNavigator(), &ContentNavigator::ItemsReady);
    QTest::keyClick(Preview(window), Qt::Key_Down, Qt::AltModifier);
    QVERIFY(ready.wait());
    QTRY_VERIFY(!window.IsPreviewMode());
    QCOMPARE(window.GetNavigator().GetLocation().host, series + QStringLiteral("/第1卷 番外"));
    QVERIFY2(Toasts(window).contains(QStringLiteral("There are no images in this folder")),
             qPrintable(Toasts(window).join(u'|')));
}

void TestMainWindow::previewMode_nextFolderCannotBeOpened_showsWhyInTheThumbnails()
{
    // An archive that cannot be opened: the thumbnails say why, as when it
    // is entered; not that it has no images.
    const QString series = Data(QStringLiteral("系列"));
    CreateImages(series + QStringLiteral("/第1卷"), {QStringLiteral("001.png")});
    QFile archive(series + QStringLiteral("/第2卷.zip"));
    QVERIFY(archive.open(QIODevice::WriteOnly));
    archive.write("not an archive");
    archive.close();
    MainWindow window(*settings_, paths_);
    EnterPreviewIn(window, series + QStringLiteral("/第1卷"), 0);
    QSignalSpy ready(&window.GetNavigator(), &ContentNavigator::ItemsReady);
    QTest::keyClick(Preview(window), Qt::Key_Down, Qt::AltModifier);
    QVERIFY(ready.wait());
    QTRY_VERIFY(!window.IsPreviewMode());
    QCOMPARE(window.GetNavigator().GetLocation().host, series + QStringLiteral("/第2卷.zip"));
    QVERIFY(window.GetNavigator().GetError());
    QVERIFY(!Toasts(window).contains(QStringLiteral("There are no images in this folder")));
}

void TestMainWindow::previewMode_mouseBackButton_returnsToTheThumbnails()
{
    MainWindow window(*settings_, paths_);
    EnterPreviewAt(window, 3);
    QTest::mouseClick(Preview(window)->viewport(), Qt::XButton2);  // forward: nothing
    QVERIFY(window.IsPreviewMode());
    QTest::mouseClick(Preview(window)->viewport(), Qt::XButton1);
    QVERIFY(!window.IsPreviewMode());
    QCOMPARE(window.GetNavigator().GetLocation().host, Data(QStringLiteral("作品A")));
}

void TestMainWindow::previewMode_cursorHiddenByKeys_sideButtonOrSliderWheelShowsIt()
{
    // docs/milestones/M30-startup-history.md, M30-21, code review: the side
    // buttons, and the wheel while the keys go to a page, are this window's
    // (they never reach the page): they too show the cursor a key hid.
    const QString folder = Data(QStringLiteral("游標"));
    CreateImages(folder,
                 {QStringLiteral("001.png"), QStringLiteral("002.png"), QStringLiteral("003.png")});
    MainWindow window(*settings_, paths_);
    EnterPreviewIn(window, folder, 1);
    PreviewPanel* preview = Preview(window);
    QWidget* view = preview->viewport();
    const QPoint at(view->width() / 2 + 40, view->height() / 2);
    QTest::mouseMove(view, at);
    QTRY_COMPARE(view->cursor().shape(), Qt::BitmapCursor);
    QTest::keyClick(preview, Qt::Key_Down);  // scrolls: the page stays
    QCOMPARE(view->cursor().shape(), Qt::BlankCursor);
    QTest::mouseClick(view, Qt::XButton2, {}, at);  // forward: nothing
    QVERIFY(window.IsPreviewMode());
    QCOMPARE(view->cursor().shape(), Qt::BitmapCursor);

    QTest::keyClick(preview, Qt::Key_Down);
    QCOMPARE(view->cursor().shape(), Qt::BlankCursor);
    QTest::keyClick(preview, Qt::Key_G, Qt::ControlModifier);
    QVERIFY(window.findChild<PageSlider*>()->IsKeyboardActive());
    QWheelEvent wheel(QPointF(at), view->mapToGlobal(QPointF(at)), QPoint(), QPoint(0, -120),
                      Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
    QApplication::sendEvent(view, &wheel);
    QCOMPARE(view->cursor().shape(), Qt::ArrowCursor);  // the pointer, going to a page
}

void TestMainWindow::previewMode_cursorHiddenByKeys_pressTakenByTheWindowShowsIt()
{
    // M30-21, code review: a press this window takes as it gets it, before
    // any widget does (going to a page with the keys canceled by a press on
    // the page; the left bar's panel closed by one), shows the cursor a key
    // hid too.
    const QString folder = Data(QStringLiteral("游標"));
    CreateImages(folder,
                 {QStringLiteral("001.png"), QStringLiteral("002.png"), QStringLiteral("003.png")});
    MainWindow window(*settings_, paths_);
    EnterPreviewIn(window, folder, 1);
    PreviewPanel* preview = Preview(window);
    QWidget* view = preview->viewport();
    const QPoint at(view->width() / 2 + 40, view->height() / 2);
    QTest::mouseMove(view, at);
    QTRY_COMPARE(view->cursor().shape(), Qt::BitmapCursor);
    QTest::keyClick(preview, Qt::Key_Down);
    QCOMPARE(view->cursor().shape(), Qt::BlankCursor);
    QTest::keyClick(preview, Qt::Key_G, Qt::ControlModifier);
    auto* slider = window.findChild<PageSlider*>();
    QVERIFY(slider->IsKeyboardActive());
    const QPoint on_page = view->mapTo(&window, at);
    QTest::mousePress(window.windowHandle(), Qt::LeftButton, Qt::NoModifier, on_page);
    QVERIFY(!slider->IsKeyboardActive());  // canceled: the press taken
    QCOMPARE(view->cursor().shape(), Qt::BitmapCursor);
    QTest::mouseRelease(window.windowHandle(), Qt::LeftButton, Qt::NoModifier, on_page);
    QCOMPARE(preview->GetPageIndex(), 1);  // the page not turned
}

void TestMainWindow::previewMode_key2_showsTheCurrentImageOrTheFirst()
{
    MainWindow window(*settings_, paths_);
    NavigateAndWait(window, Data(QStringLiteral("作品A")));
    ShowWithFocusInList(window);
    List(window)->setCurrentIndex(List(window)->model()->index(0, 0));  // 第1話, a folder
    QTest::keyClick(List(window), Qt::Key_2);  // M14-09: 2 the preview mode
    QVERIFY(window.IsPreviewMode());
    QCOMPARE(Preview(window)->GetPagePath().host, Data(QStringLiteral("作品A/001.jpg")));

    QTest::keyClick(Preview(window), Qt::Key_1);                        // the thumbnails
    List(window)->setCurrentIndex(List(window)->model()->index(3, 0));  // 002.jpg
    QTest::keyClick(List(window), Qt::Key_2);
    QVERIFY(window.IsPreviewMode());
    QCOMPARE(Preview(window)->GetPagePath().host, Data(QStringLiteral("作品A/002.jpg")));
}

void TestMainWindow::previewMode_key2WithoutImages_saysSo()
{
    MainWindow window(*settings_, paths_);
    NavigateAndWait(window, data_->path());  // only 作品A
    ShowWithFocusInList(window);
    QTest::keyClick(List(window), Qt::Key_2);
    QVERIFY(!window.IsPreviewMode());
    QCOMPARE(Toasts(window), QStringList{QStringLiteral("There are no images in this folder")});
}

void TestMainWindow::previewMode_key2WhileListing_saysNothingYet()
{
    // The folder is still being listed: it may well have images.
    MainWindow window(*settings_, paths_);
    NavigateAndWait(window, data_->path());
    ShowWithFocusInList(window);
    window.GetNavigator().Navigate(VfsPath{Data(QStringLiteral("作品A")), QString()});
    QVERIFY(window.GetNavigator().IsListing());
    QTest::keyClick(List(window), Qt::Key_2);
    QVERIFY(!window.IsPreviewMode());
    QVERIFY2(Toasts(window).isEmpty(), qPrintable(Toasts(window).join(u'|')));
}

void TestMainWindow::previewMode_fileActions_workOnThePageShown()
{
    // docs/milestones/M7-preview-mode.md, 預覽模式的檔案操作: on the image
    // shown; the thumbnail mode's own ones are off.
    MainWindow window(*settings_, paths_);
    EnterPreviewAt(window, 3);  // 002.jpg
    for (const char* name : {"action_global_move_to_trash", "action_global_show_in_explorer",
                             "action_global_copy_image"}) {
        QVERIFY2(Action(window, name)->isEnabled(), name);
    }
    for (const char* name : {"action_global_rename", "action_global_cut", "action_global_copy",
                             "action_global_open_externally"}) {
        QVERIFY2(!Action(window, name)->isEnabled(), name);
    }
    QTest::keyClick(Preview(window), Qt::Key_Escape);
    QVERIFY(Action(window, "action_global_rename")->isEnabled());  // 002.jpg selected
}

void TestMainWindow::previewMode_lastPageGone_showsTheNewLastPage()
{
    // M22: the last page deleted (here by another program, then refreshed),
    // the list one shorter: the status bar read the pages by the index of the
    // page gone, past the end of the list.
    const QString album = Data(QStringLiteral("畫冊"));
    CreateImages(album,
                 {QStringLiteral("001.png"), QStringLiteral("002.png"), QStringLiteral("003.png")});
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    NavigateAndWait(window, album);
    ShowWithFocusInList(window);
    List(window)->setCurrentIndex(List(window)->model()->index(2, 0));  // 003.png
    QTest::keyClick(List(window), Qt::Key_Return);
    QVERIFY(window.IsPreviewMode());
    QCOMPARE(Preview(window)->GetPagePath().GetName(), QStringLiteral("003.png"));
    QTRY_VERIFY(Deleted(album + QStringLiteral("/003.png")));
    QSignalSpy ready(&window.GetNavigator(), &ContentNavigator::ItemsReady);
    window.GetNavigator().Refresh();
    QVERIFY(ready.wait());
    QTRY_COMPARE(Preview(window)->GetPagePath().GetName(), QStringLiteral("002.png"));
    QCOMPARE(Preview(window)->GetPageIndex(), 1);
}

void TestMainWindow::previewMode_doublePageLastSpreadGone_showsTheNewLastSpread()
{
    // M22: in the double page, the first page single: 001 | 002 003 | 004.
    // The last one deleted, the index of the page gone was past the end of
    // the list, for the status bar and the double page's actions.
    settings_->SetDoublePage(true);
    settings_->SetDoublePageFirstPageSingle(true);
    settings_->SetDoublePageWidePageSingle(false);  // the 64 x 48 test images side by side
    const QString album = Data(QStringLiteral("畫冊"));
    CreateImages(album, {QStringLiteral("001.png"), QStringLiteral("002.png"),
                         QStringLiteral("003.png"), QStringLiteral("004.png")});
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    NavigateAndWait(window, album);
    ShowWithFocusInList(window);
    List(window)->setCurrentIndex(List(window)->model()->index(3, 0));  // 004.png
    QTest::keyClick(List(window), Qt::Key_Return);
    QVERIFY(window.IsPreviewMode());
    QTRY_COMPARE(Preview(window)->GetSpreadPages(), QList<int>({3}));
    QTRY_VERIFY(Deleted(album + QStringLiteral("/004.png")));
    QSignalSpy ready(&window.GetNavigator(), &ContentNavigator::ItemsReady);
    window.GetNavigator().Refresh();
    QVERIFY(ready.wait());
    QTRY_COMPARE(Preview(window)->GetSpreadPages(), QList<int>({1, 2}));
}

void TestMainWindow::readingMode_enteredAgainAfterPagesWentInThePreviewMode_showsAPageOfTheList()
{
    // M22: the reading mode left at its last page, pages deleted in the
    // preview mode: entering the reading mode again read its pages by the
    // page it was left at, past the end of the shorter list.
    const QString album = Data(QStringLiteral("畫冊"));
    CreateImages(album,
                 {QStringLiteral("001.png"), QStringLiteral("002.png"), QStringLiteral("003.png")});
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    EnterReadingIn(window, album, 2);
    QTRY_VERIFY(Reading(window)->GetCurrentPage() >= 1);  // at the end of the column
    QTest::keyClick(Reading(window), Qt::Key_2);          // the preview mode
    QVERIFY(window.IsPreviewMode());
    QTRY_VERIFY(Deleted(album + QStringLiteral("/002.png")));
    QTRY_VERIFY(Deleted(album + QStringLiteral("/003.png")));
    QSignalSpy ready(&window.GetNavigator(), &ContentNavigator::ItemsReady);
    window.GetNavigator().Refresh();
    QVERIFY(ready.wait());
    QTRY_COMPARE(Preview(window)->GetPagePath().GetName(), QStringLiteral("001.png"));
    QTest::keyClick(Preview(window), Qt::Key_3);  // the reading mode again
    QVERIFY(window.IsReadingMode());
    QTRY_COMPARE(Reading(window)->GetCurrentPage(), 0);
    QCOMPARE(Reading(window)->GetPageCount(), 1);
}

void TestMainWindow::previewMode_navigationActions_backAndUpLeaveAndForwardIsOff()
{
    MainWindow window(*settings_, paths_);
    EnterPreviewAt(window, 3);
    QVERIFY(Action(window, "action_global_go_back")->isEnabled());  // no history, still back
    QVERIFY(Action(window, "action_global_go_up")->isEnabled());
    QVERIFY(!Action(window, "action_global_go_forward")->isEnabled());
    QTest::keyClick(Preview(window), Qt::Key_Escape);
    QVERIFY(!Action(window, "action_global_go_back")->isEnabled());  // the first location
}

void TestMainWindow::previewMode_failedPage_isReportedToTheErrorCenter()
{
    // The test images are not real images: the page fails, for the error
    // list (M10).
    MainWindow window(*settings_, paths_);
    QSignalSpy shown(Preview(window), &PreviewPanel::PageShown);
    OpenAndWait(window, {Data(QStringLiteral("作品A/002.jpg"))});
    QVERIFY(shown.count() > 0 || shown.wait());
    const QList<LoadError> errors = window.GetErrorCenter().GetErrors();
    QCOMPARE(errors.size(), 1);
    QCOMPARE(errors.first().path.host, Data(QStringLiteral("作品A/002.jpg")));
}

void TestMainWindow::CreateImages(const QString& folder, const QStringList& names)
{
    QVERIFY(QDir().mkpath(folder));
    for (const QString& name : names) {
        QVERIFY(QFile::copy(TestImagePath(QStringLiteral("png/rgb.png")), folder + u'/' + name));
    }
}

void TestMainWindow::CreateAnimation(const QString& folder)
{
    CreateImages(folder, {QStringLiteral("002.png")});
    QVERIFY(QFile::copy(TestImagePath(QStringLiteral("qt/animation.gif")),
                        folder + QStringLiteral("/001.gif")));
}

void TestMainWindow::EnterPreviewIn(MainWindow& window, const QString& folder, int row)
{
    if (window.GetNavigator().GetLocation().host != folder) {
        NavigateAndWait(window, folder);
        ShowWithFocusInList(window);
    }
    QSignalSpy shown(Preview(window), &PreviewPanel::PageShown);
    List(window)->setCurrentIndex(List(window)->model()->index(row, 0));
    QTest::keyClick(List(window), Qt::Key_Return);
    QVERIFY(window.IsPreviewMode());
    QVERIFY(shown.count() > 0 || shown.wait());
}

void TestMainWindow::EnterReadingIn(MainWindow& window, const QString& folder, int row)
{
    if (window.GetNavigator().GetLocation().host != folder) {
        NavigateAndWait(window, folder);
        ShowWithFocusInList(window);
    }
    List(window)->setCurrentIndex(List(window)->model()->index(row, 0));
    QTest::keyClick(List(window), Qt::Key_3);
    QVERIFY(window.IsReadingMode());
    QTRY_VERIFY(!window.IsLoading() && Reading(window)->GetCurrentPage() >= 0);
}

void TestMainWindow::previewMode_statusBar_showsThePageItsNameAndTheZoom()
{
    const QString album = Data(QStringLiteral("畫冊"));
    CreateImages(album,
                 {QStringLiteral("001.png"), QStringLiteral("002.png"), QStringLiteral("003.png")});
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    auto* slider_bar = window.findChild<QWidget*>(QStringLiteral("pageSliderBar"));
    auto* name = window.findChild<QLabel*>(QStringLiteral("pageNameLabel"));
    auto* zoom = window.findChild<QLabel*>(QStringLiteral("zoomLabel"));
    auto* counts = window.findChild<QLabel*>(QStringLiteral("itemCountLabel"));
    NavigateAndWait(window, album);
    ShowWithFocusInList(window);
    // The thumbnail mode: its status bar, without the page slider.
    QVERIFY(!slider_bar->isVisible());
    QVERIFY(!PageNumber(window)->isVisible());
    QVERIFY(!name->isVisible());
    QVERIFY(!zoom->isVisible());
    QVERIFY(counts->isVisible());

    EnterPreviewIn(window, album, 1);  // 002.png
    QVERIFY(slider_bar->isVisible());
    QVERIFY(PageNumber(window)->isVisible());
    QCOMPARE(PageNumber(window)->text(), QStringLiteral("Page 2 of 3"));
    QVERIFY(name->isVisible());
    QCOMPARE(name->text(), QStringLiteral("002.png"));
    QVERIFY(zoom->isVisible());
    const double scale = Preview(window)->GetGeometry().GetScale();
    QCOMPARE(zoom->text(), QStringLiteral("%1%").arg(qRound(scale * 100)));
    QVERIFY(!counts->isVisible());
    QVERIFY(!window.findChild<QLabel*>(QStringLiteral("selectionLabel"))->isVisible());
    QCOMPARE(Slider(window)->minimum(), 1);
    QCOMPARE(Slider(window)->maximum(), 3);
    QCOMPARE(Slider(window)->value(), 2);

    // They follow the page; the zoom follows the view.
    QTest::keyClick(Preview(window), Qt::Key_PageDown);
    QCOMPARE(PageNumber(window)->text(), QStringLiteral("Page 3 of 3"));
    QCOMPARE(name->text(), QStringLiteral("003.png"));
    QCOMPARE(Slider(window)->value(), 3);
    QVERIFY(zoom->text() != QStringLiteral("100%"));  // fits the window, enlarged
    Preview(window)->SetDisplayMode(DisplayMode::OriginalSize);
    QCOMPARE(zoom->text(), QStringLiteral("100%"));

    QTest::keyClick(Preview(window), Qt::Key_Escape);
    QVERIFY(!slider_bar->isVisible());
    QVERIFY(!PageNumber(window)->isVisible());
    QVERIFY(!name->isVisible());
    QVERIFY(!zoom->isVisible());
    QVERIFY(counts->isVisible());
}

void TestMainWindow::previewMode_longerName_isShownWholeAtOnce()
{
    // The status bar is laid out as the page changes: a longer name gets its
    // room at once, not only once the layout's request comes round (on macOS,
    // where digits differ in width, even 003.png after 002.png).
    const QString album = Data(QStringLiteral("畫冊"));
    CreateImages(album, {QStringLiteral("1.png"), QStringLiteral("2 a longer name.png")});
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    EnterPreviewIn(window, album, 0);
    auto* name = window.findChild<QLabel*>(QStringLiteral("pageNameLabel"));
    QCOMPARE(name->text(), QStringLiteral("1.png"));
    QTest::keyClick(Preview(window), Qt::Key_PageDown);
    QCOMPARE(name->text(), QStringLiteral("2 a longer name.png"));
}

void TestMainWindow::previewMode_failedPage_showsNoZoom()
{
    // The test images of 作品A are not real images: the page fails.
    MainWindow window(*settings_, paths_);
    EnterPreviewIn(window, Data(QStringLiteral("作品A")), 2);  // 001.jpg
    QCOMPARE(PageNumber(window)->text(), QStringLiteral("Page 1 of 2"));
    QCOMPARE(window.findChild<QLabel*>(QStringLiteral("pageNameLabel"))->text(),
             QStringLiteral("001.jpg"));
    QCOMPARE(window.findChild<QLabel*>(QStringLiteral("zoomLabel"))->text(),
             QString(QChar(0x2014)));
}

void TestMainWindow::previewMode_openedImage_showsItsNumberOnceItsFolderIsListed()
{
    MainWindow window(*settings_, paths_);
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    QSignalSpy ready(&window.GetNavigator(), &ContentNavigator::ItemsReady);
    window.OpenPaths({Data(QStringLiteral("作品A/002.jpg"))});
    // Shown at once, while its folder is listed: which page it is, is not
    // known yet.
    QVERIFY(window.IsPreviewMode());
    QVERIFY(!PageNumber(window)->isVisible());
    // Its name, once the status bar is laid out again for it.
    QTRY_COMPARE(window.findChild<QLabel*>(QStringLiteral("pageNameLabel"))->text(),
                 QStringLiteral("002.jpg"));
    QVERIFY(ready.count() > 0 || ready.wait());
    QVERIFY(PageNumber(window)->isVisible());
    QCOMPARE(PageNumber(window)->text(), QStringLiteral("Page 2 of 2"));
    QCOMPARE(Slider(window)->value(), 2);
}

void TestMainWindow::previewMode_longName_isShortenedInTheMiddle()
{
    const QString album = Data(QStringLiteral("畫冊"));
    const QString long_name = QString(80, u'長') + QStringLiteral("_end.png");
    CreateImages(album, {long_name});
    MainWindow window(*settings_, paths_);
    window.resize(600, 400);
    EnterPreviewIn(window, album, 0);
    const QLabel* name = window.findChild<QLabel*>(QStringLiteral("pageNameLabel"));
    QTRY_VERIFY(name->text().contains(QChar(0x2026)));
    QVERIFY(name->text().endsWith(QStringLiteral("_end.png")));  // the extension stays
    QCOMPARE(name->toolTip(), long_name);
    QCOMPARE(window.width(), 600);  // the name does not widen the window
}

void TestMainWindow::previewMode_statusBar_keepsItsHeight()
{
    // With the style sheet: the page number is a button, higher than a label
    // in the style, but kept to the height of the line.
    ApplyTheme(ThemePreference::Dark);
    const QString album = Data(QStringLiteral("畫冊"));
    CreateImages(album, {QStringLiteral("001.png"), QStringLiteral("002.png")});
    MainWindow window(*settings_, paths_);
    NavigateAndWait(window, album);
    ShowWithFocusInList(window);
    window.layout()->activate();
    const int height = window.statusBar()->height();
    EnterPreviewIn(window, album, 0);
    window.layout()->activate();
    QCOMPARE(window.statusBar()->height(), height);
}

void TestMainWindow::previewMode_entering_scalesThePageForTheRoomLeftByThePageSlider()
{
    // The page slider shows before the page is loaded: the page is scaled
    // once, for the view as it is with the slider, not again after it.
    const QString album = Data(QStringLiteral("大圖"));
    QVERIFY(QDir().mkpath(album));
    QImage image(1200, 1800, QImage::Format_RGB32);  // taller than the window: scaled down
    image.fill(Qt::gray);
    QVERIFY(image.save(album + QStringLiteral("/001.png")));
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    EnterPreviewIn(window, album, 0);
    const PreviewPanel* preview = Preview(window);
    QVERIFY(!preview->GetScaledImage().isNull());
    QCOMPARE(preview->GetScaledImage().size(), preview->GetGeometry().GetScaledSize());
}

void TestMainWindow::previewMode_pageSliderDragged_showsThePageWhenLetGo()
{
    const QString album = Data(QStringLiteral("畫冊"));
    CreateImages(album, {QStringLiteral("001.png"), QStringLiteral("002.png"),
                         QStringLiteral("003.png"), QStringLiteral("004.png")});
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    EnterPreviewIn(window, album, 0);
    QSlider* slider = Slider(window);
    QVERIFY(slider->isEnabled());

    // While it is dragged, only the page number follows it.
    slider->setSliderDown(true);
    slider->setSliderPosition(4);
    QCOMPARE(PageNumber(window)->text(), QStringLiteral("Page 4 of 4"));
    slider->setSliderPosition(3);
    QCOMPARE(PageNumber(window)->text(), QStringLiteral("Page 3 of 4"));
    QCOMPARE(Preview(window)->GetPageIndex(), 0);
    QVERIFY(!Preview(window)->IsLoading());

    QSignalSpy shown(Preview(window), &PreviewPanel::PageShown);
    slider->setSliderDown(false);
    QCOMPARE(Preview(window)->GetPageIndex(), 2);
    QVERIFY(shown.wait());
    QCOMPARE(Preview(window)->GetPage().path.host, album + QStringLiteral("/003.png"));
    QCOMPARE(slider->value(), 3);
    QCOMPARE(PageNumber(window)->text(), QStringLiteral("Page 3 of 4"));

    // Back where it was: the page stays, with its number.
    slider->setSliderDown(true);
    slider->setSliderPosition(1);
    slider->setSliderPosition(3);
    slider->setSliderDown(false);
    QCOMPARE(Preview(window)->GetPageIndex(), 2);
    QVERIFY(!Preview(window)->IsLoading());
    QCOMPARE(PageNumber(window)->text(), QStringLiteral("Page 3 of 4"));
}

void TestMainWindow::previewMode_pageSliderClicked_goesThereWithTheFirstPageOnTheLeft()
{
    // The pages go right to left (the default), the slider left to right.
    const QString album = Data(QStringLiteral("畫冊"));
    CreateImages(album, {QStringLiteral("001.png"), QStringLiteral("002.png"),
                         QStringLiteral("003.png"), QStringLiteral("004.png")});
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    EnterPreviewIn(window, album, 3);  // the last page
    QCOMPARE(Preview(window)->GetReadingDirection(), ReadingDirection::RightToLeft);
    QSlider* slider = Slider(window);
    QVERIFY(!slider->invertedAppearance());
    QCOMPARE(slider->value(), 4);

    const int middle = slider->height() / 2;
    QTest::mouseClick(slider, Qt::LeftButton, Qt::NoModifier, QPoint(slider->width() / 20, middle));
    QCOMPARE(Preview(window)->GetPageIndex(), 0);
    QCOMPARE(slider->value(), 1);
    QTest::mouseClick(slider, Qt::LeftButton, Qt::NoModifier,
                      QPoint(slider->width() * 19 / 20, middle));
    QCOMPARE(Preview(window)->GetPageIndex(), 3);
    QCOMPARE(slider->value(), 4);
}

void TestMainWindow::previewMode_goToPage_keysMoveTheSliderUntilEnter()
{
    // docs/milestones/M9.5-keyboard.md, 跳頁: Ctrl+G operates the page slider
    // by keys, the thumbnails above it as when it is dragged, the keys in the
    // status bar; the page shown stays until Enter.
    const QString album = Data(QStringLiteral("畫冊"));
    QStringList names;
    for (int i = 1; i <= 30; ++i) {
        names << QStringLiteral("%1.png").arg(i, 3, 10, QLatin1Char('0'));
    }
    CreateImages(album, names);
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    EnterPreviewIn(window, album, 0);
    QSlider* slider = Slider(window);
    const auto* page_name = window.findChild<ElidedLabel*>(QStringLiteral("pageNameLabel"));
    // The Go menu's item opens no dialog: no "…" (圖 2).
    QCOMPARE(Preview(window)->GetAction(KeyAction::GoToPage)->text(),
             QStringLiteral("&Go to Page"));
    QTest::keyClick(Preview(window), Qt::Key_G, Qt::ControlModifier);
    QVERIFY(slider->hasFocus());
    QVERIFY(SliderThumbnails(window)->isVisible());
    QVERIFY2(page_name->GetFullText().contains(QLatin1String("Enter")),
             qPrintable(page_name->GetFullText()));
    QCOMPARE(PageNumber(window)->text(), QStringLiteral("Page 1 of 30"));

    const auto press = [slider](Qt::Key key) {
        QTest::keyClick(slider, key);
    };
    press(Qt::Key_Right);
    QCOMPARE(slider->sliderPosition(), 2);
    press(Qt::Key_PageDown);
    QCOMPARE(slider->sliderPosition(), 12);
    press(Qt::Key_PageUp);
    QCOMPARE(slider->sliderPosition(), 2);
    press(Qt::Key_End);
    QCOMPARE(slider->sliderPosition(), 30);
    press(Qt::Key_Home);
    QCOMPARE(slider->sliderPosition(), 1);
    press(Qt::Key_Left);  // at the first page
    QCOMPARE(slider->sliderPosition(), 1);
    // Other keys do nothing meanwhile; Tab keeps the focus.
    press(Qt::Key_Tab);
    press(Qt::Key_Space);
    press(Qt::Key_A);
    QCOMPARE(slider->sliderPosition(), 1);
    QVERIFY(slider->hasFocus());
    // Digits make a page number ("2" is not the preview mode meanwhile);
    // Backspace takes the last back, and without any the handle goes back
    // where it was; past the pages, the last.
    press(Qt::Key_PageDown);
    press(Qt::Key_2);
    press(Qt::Key_5);
    QCOMPARE(slider->sliderPosition(), 25);
    QCOMPARE(PageNumber(window)->text(), QStringLiteral("Page 25 of 30"));
    QVERIFY(window.IsPreviewMode());
    press(Qt::Key_Backspace);
    QCOMPARE(slider->sliderPosition(), 2);
    press(Qt::Key_Backspace);
    QCOMPARE(slider->sliderPosition(), 11);
    QCOMPARE(PageNumber(window)->text(), QStringLiteral("Page 11 of 30"));
    press(Qt::Key_9);
    press(Qt::Key_9);
    QCOMPARE(slider->sliderPosition(), 30);
    QCOMPARE(Preview(window)->GetPageIndex(), 0);  // the page shown stays
    QCOMPARE(slider->value(), 1);

    press(Qt::Key_Return);
    QCOMPARE(Preview(window)->GetPageIndex(), 29);
    QVERIFY(!SliderThumbnails(window)->isVisible());
    QCOMPARE(PageNumber(window)->text(), QStringLiteral("Page 30 of 30"));
    QCOMPARE(page_name->GetFullText(), QStringLiteral("030.png"));
    QVERIFY(window.focusWidget() == Preview(window));  // the keys turn the pages again
}

void TestMainWindow::previewMode_goToPage_escOrTheFocusElsewhere_cancels()
{
    const QString album = Data(QStringLiteral("畫冊"));
    CreateImages(album, {QStringLiteral("001.png"), QStringLiteral("002.png"),
                         QStringLiteral("003.png"), QStringLiteral("004.png")});
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    EnterPreviewIn(window, album, 1);
    QSlider* slider = Slider(window);
    QTest::keyClick(Preview(window), Qt::Key_G, Qt::ControlModifier);
    QTest::keyClick(slider, Qt::Key_End);
    QTest::keyClick(slider, Qt::Key_Escape);
    QCOMPARE(slider->sliderPosition(), 2);
    QCOMPARE(Preview(window)->GetPageIndex(), 1);
    QVERIFY(!SliderThumbnails(window)->isVisible());
    QVERIFY(window.IsPreviewMode());  // Esc only ended it
    QVERIFY(window.focusWidget() == Preview(window));

    // The page number starts it too; the focus elsewhere cancels.
    QTest::mouseClick(PageNumber(window), Qt::LeftButton);
    QVERIFY(slider->hasFocus());
    QTest::keyClick(slider, Qt::Key_End);
    auto* location = window.findChild<QLineEdit*>(QStringLiteral("locationEdit"));
    QTest::mouseClick(location, Qt::LeftButton);
    QVERIFY(location->hasFocus());
    QCOMPARE(slider->sliderPosition(), 2);
    QCOMPARE(Preview(window)->GetPageIndex(), 1);
    QVERIFY(!SliderThumbnails(window)->isVisible());
    QCOMPARE(PageNumber(window)->text(), QStringLiteral("Page 2 of 4"));
}

void TestMainWindow::previewMode_goToPage_pageNumberClickedWhileTypingTheScale_startsIt()
{
    // M23 (the full review): typing the scale, a click on the page number.
    // The typing ended as the slider took the focus, giving it to the page:
    // the keys ended before they started, and the thumbnails and the keys'
    // hints stayed, also after Esc.
    const QString album = Data(QStringLiteral("畫冊"));
    CreateImages(album, {QStringLiteral("001.png"), QStringLiteral("002.png"),
                         QStringLiteral("003.png"), QStringLiteral("004.png")});
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    EnterPreviewIn(window, album, 1);
    auto* input = window.findChild<QLineEdit*>(QStringLiteral("zoomInput"));
    QTest::mouseClick(window.findChild<QLabel*>(QStringLiteral("zoomLabel")), Qt::LeftButton);
    QVERIFY(input->hasFocus());
    QTest::mouseClick(PageNumber(window), Qt::LeftButton);
    QVERIFY(!input->isVisible());
    QSlider* slider = Slider(window);
    QVERIFY(slider->hasFocus());
    QVERIFY(SliderThumbnails(window)->isVisible());
    QTest::keyClick(slider, Qt::Key_End);
    QCOMPARE(slider->sliderPosition(), 4);
    QTest::keyClick(slider, Qt::Key_Escape);
    QVERIFY(!SliderThumbnails(window)->isVisible());
    QCOMPARE(window.findChild<QLabel*>(QStringLiteral("pageNameLabel"))->text(),
             QStringLiteral("002.png"));
    QCOMPARE(Preview(window)->GetPageIndex(), 1);
}

// docs/milestones/M29.5-tree-jump-redo.md, 設計重點 1: while the keys
// operate the slider, a click on a thumbnail goes to its page, the target's
// as Enter; the mouse over one, a pointing hand; the hint says so.
void TestMainWindow::previewMode_goToPage_thumbnailClicked_goesThere()
{
    const QString album = Data(QStringLiteral("畫冊"));
    QStringList names;
    for (int i = 1; i <= 9; ++i) {
        names << QStringLiteral("%1.png").arg(i, 3, 10, QLatin1Char('0'));
    }
    CreateImages(album, names);
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    EnterPreviewIn(window, album, 4);
    QWindow* handle = window.windowHandle();
    PageSliderPreview* strip = SliderThumbnails(window);
    const auto* page_name = window.findChild<ElidedLabel*>(QStringLiteral("pageNameLabel"));
    QTest::keyClick(Preview(window), Qt::Key_G, Qt::ControlModifier);
    QVERIFY(strip->isVisible());
    QVERIFY2(page_name->GetFullText().startsWith(QLatin1String("Click a thumbnail, Enter: Go   ")),
             qPrintable(page_name->GetFullText()));
    const int place = int(strip->GetPlaces().indexOf(2));  // the third page
    QVERIFY(place >= 0);
    const QPoint on = strip->mapTo(&window, strip->GetPlaceRect(place).center());
    QTest::mouseMove(handle, QPoint(5, 5));  // from elsewhere: a move there is one
    QTest::mouseMove(handle, on);
    QCOMPARE(strip->GetHoveredPlace(), place);
    QCOMPARE(strip->cursor().shape(), Qt::PointingHandCursor);
    QTest::mouseClick(handle, Qt::LeftButton, Qt::NoModifier, on);
    QCOMPARE(Preview(window)->GetPageIndex(), 2);
    QVERIFY(!strip->isVisible());
    QVERIFY(!Slider(window)->hasFocus());
    // The target's: as Enter.
    QTest::keyClick(Preview(window), Qt::Key_G, Qt::ControlModifier);
    QTest::keyClick(Slider(window), Qt::Key_6);
    const QList<int> places = strip->GetPlaces();
    const int middle = int(places.size() / 2);
    QCOMPARE(places.at(middle), 5);
    QTest::mouseClick(handle, Qt::LeftButton, Qt::NoModifier,
                      strip->mapTo(&window, strip->GetPlaceRect(middle).center()));
    QCOMPARE(Preview(window)->GetPageIndex(), 5);
    QVERIFY(!strip->isVisible());
}

void TestMainWindow::previewMode_goToPage_thumbnailDoubleClicked_goesThereOnly()
{
    // Code review (M29.5): the thumbnails gone with the first click, the
    // second of a double-click there is no click on the page under them
    // (which turned it, clicking turning pages).
    settings_->SetPreviewClickToTurn(true);
    const QString album = Data(QStringLiteral("畫冊"));
    QStringList names;
    for (int i = 1; i <= 9; ++i) {
        names << QStringLiteral("%1.png").arg(i, 3, 10, QLatin1Char('0'));
    }
    CreateImages(album, names);
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    EnterPreviewIn(window, album, 4);
    QWindow* handle = window.windowHandle();
    PageSliderPreview* strip = SliderThumbnails(window);
    QTest::keyClick(Preview(window), Qt::Key_G, Qt::ControlModifier);
    const int place = int(strip->GetPlaces().indexOf(2));
    QVERIFY(place >= 0);
    const QPoint on = strip->mapTo(&window, strip->GetPlaceRect(place).center());
    QTest::mouseMove(handle, on);
    QTest::mouseClick(handle, Qt::LeftButton, Qt::NoModifier, on);
    QCOMPARE(Preview(window)->GetPageIndex(), 2);
    QVERIFY(!strip->isVisible());
    QTest::mouseDClick(handle, Qt::LeftButton, Qt::NoModifier, on);
    QTest::mouseRelease(handle, Qt::LeftButton, Qt::NoModifier, on);
    QCOMPARE(Preview(window)->GetPageIndex(), 2);
    QVERIFY(!window.isFullScreen());
}

void TestMainWindow::previewMode_goToPage_wheelAnywhere_movesTheTargetNotThePage()
{
    // While the keys operate the slider (docs/milestones/
    // M29.5-tree-jump-redo.md, M29.5-01), the wheel anywhere in the window
    // moves the target as → does, the page under it staying; a touchpad
    // down and up nothing, across by its amount; a press stops what is left
    // of its swipe.
    const QString album = Data(QStringLiteral("畫冊"));
    QStringList names;
    for (int i = 1; i <= 9; ++i) {
        names << QStringLiteral("%1.png").arg(i, 3, 10, QLatin1Char('0'));
    }
    CreateImages(album, names);
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    EnterPreviewIn(window, album, 4);
    PageSliderPreview* strip = SliderThumbnails(window);
    QSlider* slider = Slider(window);
    const auto* page_name = window.findChild<ElidedLabel*>(QStringLiteral("pageNameLabel"));
    const auto wheel = [](QWidget* widget, QPoint angle, quint64 time) {
        const QPointF at(widget->width() / 2.0, widget->height() / 2.0);
        QWheelEvent event(at, widget->mapToGlobal(at), QPoint(), angle, Qt::NoButton,
                          Qt::NoModifier, Qt::NoScrollPhase, false);
        event.setTimestamp(time);
        QApplication::sendEvent(widget, &event);
    };
    QTest::keyClick(Preview(window), Qt::Key_G, Qt::ControlModifier);
    QVERIFY(slider->hasFocus());
    QVERIFY2(page_name->GetFullText().contains(QLatin1String("wheel")) &&
                 page_name->GetFullText().contains(QLatin1String("Drag the thumbnails: Move")),
             qPrintable(page_name->GetFullText()));
    // The wheel over the page: down, on.
    wheel(Preview(window)->viewport(), QPoint(0, -120), 1000);
    QCOMPARE(PageNumber(window)->text(), QStringLiteral("Page 6 of 9"));
    QCOMPARE(Preview(window)->GetPageIndex(), 4);
    const int middle = int(strip->GetPlaces().size() / 2);
    QCOMPARE(strip->GetPlaces().at(middle), 5);
    // A touchpad down: nothing.
    quint64 time = 1500;
    for (int i = 0; i < 20; ++i, time += 10) {
        wheel(Preview(window)->viewport(), QPoint(0, -30), time);
    }
    QCOMPARE(PageNumber(window)->text(), QStringLiteral("Page 6 of 9"));
    // Tilted over the thumbnails: right, on.
    wheel(strip, QPoint(-120, 0), 2000);
    QCOMPARE(PageNumber(window)->text(), QStringLiteral("Page 7 of 9"));
    // A touchpad across: a page for each thousand; a press meanwhile stops
    // the rest of the swipe.
    time = 3000;
    for (int i = 0; i < 20; ++i, time += 10) {
        wheel(Preview(window)->viewport(), QPoint(-50, 0), time);
    }
    QCOMPARE(PageNumber(window)->text(), QStringLiteral("Page 8 of 9"));
    const QPoint handle_at =
        slider->mapTo(&window, QPoint(slider->width() * 7 / 8, slider->height() / 2));
    QTest::mousePress(window.windowHandle(), Qt::LeftButton, Qt::NoModifier, handle_at);
    QTest::mouseRelease(window.windowHandle(), Qt::LeftButton, Qt::NoModifier, handle_at);
    QVERIFY(slider->hasFocus());  // still choosing
    const QString after_press = PageNumber(window)->text();
    for (int i = 0; i < 40; ++i, time += 10) {
        wheel(Preview(window)->viewport(), QPoint(-50, 0), time);
    }
    QCOMPARE(PageNumber(window)->text(), after_press);
    // The press on the slider may have put the handle under it: Enter goes
    // where the handle is.
    const int target = slider->sliderPosition() - 1;
    QTest::keyClick(slider, Qt::Key_Return);
    QCOMPARE(Preview(window)->GetPageIndex(), target);
    QVERIFY(!strip->isVisible());
}

void TestMainWindow::previewMode_goToPage_thumbnailsDragged_moveTheTargetLetGoStillChoosing()
{
    // M29.5-01: the thumbnails dragged across follow the mouse, the target
    // with them; let go, the page is not gone to, the keys go on from there.
    const QString album = Data(QStringLiteral("畫冊"));
    QStringList names;
    for (int i = 1; i <= 9; ++i) {
        names << QStringLiteral("%1.png").arg(i, 3, 10, QLatin1Char('0'));
    }
    CreateImages(album, names);
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    EnterPreviewIn(window, album, 4);
    QWindow* handle = window.windowHandle();
    PageSliderPreview* strip = SliderThumbnails(window);
    QSlider* slider = Slider(window);
    QTest::keyClick(Preview(window), Qt::Key_G, Qt::ControlModifier);
    QVERIFY(strip->isVisible());
    const int middle = int(strip->GetPlaces().size() / 2);
    QVERIFY(middle >= 2);
    const int step =
        strip->GetPlaceRect(middle + 2).left() - strip->GetPlaceRect(middle + 1).left();
    const QPoint start = strip->mapTo(&window, strip->GetPlaceRect(middle).center());
    QTest::mouseMove(handle, QPoint(5, 5));
    QTest::mousePress(handle, Qt::LeftButton, Qt::NoModifier, start);
    QTest::mouseMove(handle, start - QPoint(step, 0));
    QTest::mouseMove(handle, start - QPoint(2 * step + step / 4, 0));
    QCOMPARE(PageNumber(window)->text(), QStringLiteral("Page 7 of 9"));
    QCOMPARE(strip->GetPlaces().at(middle), 6);
    QCOMPARE(strip->cursor().shape(), Qt::ClosedHandCursor);
    QTest::mouseRelease(handle, Qt::LeftButton, Qt::NoModifier,
                        start - QPoint(2 * step + step / 4, 0));
    QCOMPARE(Preview(window)->GetPageIndex(), 4);
    QVERIFY(strip->isVisible());
    QVERIFY(slider->hasFocus());
    QTest::keyClick(slider, Qt::Key_Right);
    QCOMPARE(PageNumber(window)->text(), QStringLiteral("Page 8 of 9"));
    QTest::keyClick(slider, Qt::Key_Return);
    QCOMPARE(Preview(window)->GetPageIndex(), 7);
    QVERIFY(!strip->isVisible());
}

void TestMainWindow::previewMode_goToPage_emptyPlaceOrAnotherButton_cancels()
{
    // A place beyond the first page, or another button than the left: as a
    // click elsewhere, it cancels.
    const QString album = Data(QStringLiteral("畫冊"));
    CreateImages(album, {QStringLiteral("001.png"), QStringLiteral("002.png"),
                         QStringLiteral("003.png"), QStringLiteral("004.png")});
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    EnterPreviewIn(window, album, 0);
    QWindow* handle = window.windowHandle();
    PageSliderPreview* strip = SliderThumbnails(window);
    QTest::keyClick(Preview(window), Qt::Key_G, Qt::ControlModifier);
    const int middle = int(strip->GetPlaces().size() / 2);
    QVERIFY(middle > 0);
    QCOMPARE(strip->GetPlaces().at(middle - 1), -1);
    QTest::mouseClick(handle, Qt::LeftButton, Qt::NoModifier,
                      strip->mapTo(&window, strip->GetPlaceRect(middle - 1).center()));
    QVERIFY(!strip->isVisible());
    QVERIFY(!Slider(window)->hasFocus());
    QCOMPARE(Preview(window)->GetPageIndex(), 0);
    QTest::keyClick(Preview(window), Qt::Key_G, Qt::ControlModifier);
    QVERIFY(strip->isVisible());
    QTest::mouseClick(handle, Qt::RightButton, Qt::NoModifier,
                      strip->mapTo(&window, strip->GetPlaceRect(middle + 1).center()));
    QVERIFY(!strip->isVisible());
    QCOMPARE(Preview(window)->GetPageIndex(), 0);
}

void TestMainWindow::previewMode_goToPage_sliderThumbnailsOff_hintWithoutTheClick()
{
    settings_->SetSliderThumbnails(false);
    const QString album = Data(QStringLiteral("畫冊"));
    CreateImages(album, {QStringLiteral("001.png"), QStringLiteral("002.png")});
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    EnterPreviewIn(window, album, 0);
    const auto* page_name = window.findChild<ElidedLabel*>(QStringLiteral("pageNameLabel"));
    QTest::keyClick(Preview(window), Qt::Key_G, Qt::ControlModifier);
    QVERIFY(Slider(window)->hasFocus());
    QVERIFY(page_name->GetFullText().contains(QLatin1String("Enter")));
    QVERIFY(!page_name->GetFullText().contains(QLatin1String("thumbnail")));
}

void TestMainWindow::previewMode_sliderDragged_thumbnailsLetTheMouseThrough()
{
    // Dragging the slider: the thumbnails are under the mouse.
    const QString album = Data(QStringLiteral("畫冊"));
    CreateImages(album,
                 {QStringLiteral("001.png"), QStringLiteral("002.png"), QStringLiteral("003.png")});
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    EnterPreviewIn(window, album, 0);
    PressSliderAtTheEnd(window);
    PageSliderPreview* strip = SliderThumbnails(window);
    QVERIFY(strip->isVisible());
    QVERIFY(strip->testAttribute(Qt::WA_TransparentForMouseEvents));
    QTest::mouseRelease(Slider(window), Qt::LeftButton);
}

void TestMainWindow::previewMode_goToPage_clickOnThePage_onlyCancels()
{
    // A click on the page while the keys operate the slider cancels, as Esc:
    // it does not turn the page as well (clicking turns pages, the default).
    // So does a second click on the page number. The clicks come to the
    // window, as the system's do: the page takes the focus after.
    settings_->SetPreviewClickToTurn(true);
    const QString album = Data(QStringLiteral("畫冊"));
    CreateImages(album, {QStringLiteral("001.png"), QStringLiteral("002.png"),
                         QStringLiteral("003.png"), QStringLiteral("004.png")});
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    EnterPreviewIn(window, album, 1);
    QSlider* slider = Slider(window);
    QWindow* handle = window.windowHandle();
    // The half to the next page: right to left (the default), the left one
    // (M26-05).
    const QPoint next_half =
        Preview(window)->mapTo(&window, QPoint(Preview(window)->width() / 4, 10));
    QTest::keyClick(Preview(window), Qt::Key_G, Qt::ControlModifier);
    QTest::keyClick(slider, Qt::Key_End);
    QTest::mouseClick(handle, Qt::LeftButton, Qt::NoModifier, next_half);
    QCOMPARE(Preview(window)->GetPageIndex(), 1);
    QCOMPARE(slider->sliderPosition(), 2);
    QVERIFY(!SliderThumbnails(window)->isVisible());
    QVERIFY(Preview(window)->hasFocus());
    QTest::mouseClick(handle, Qt::LeftButton, Qt::NoModifier, next_half);  // a click again
    QCOMPARE(Preview(window)->GetPageIndex(), 2);

    const QPoint number = PageNumber(window)->mapTo(&window, PageNumber(window)->rect().center());
    QTest::mouseClick(handle, Qt::LeftButton, Qt::NoModifier, number);
    QVERIFY(slider->hasFocus());
    QTest::mouseClick(handle, Qt::LeftButton, Qt::NoModifier, number);
    QVERIFY(!slider->hasFocus());
    QVERIFY(Preview(window)->hasFocus());
    QVERIFY(!SliderThumbnails(window)->isVisible());
}

void TestMainWindow::previewMode_goToPage_autoHiddenBottomBar_isShownMeanwhile()
{
    settings_->SetBarMode(LayoutBar::Bottom, BarMode::AutoHide);
    const QString album = Data(QStringLiteral("畫冊"));
    CreateImages(album, {QStringLiteral("001.png"), QStringLiteral("002.png"),
                         QStringLiteral("003.png"), QStringLiteral("004.png")});
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    EnterPreviewIn(window, album, 0);
    QSlider* slider = Slider(window);
    QVERIFY(!slider->isVisible());
    QTest::keyClick(Preview(window), Qt::Key_G, Qt::ControlModifier);
    QVERIFY(slider->isVisible());
    QVERIFY(slider->hasFocus());
    QVERIFY(SliderThumbnails(window)->isVisible());
    QTest::keyClick(slider, Qt::Key_Right);
    QTest::keyClick(slider, Qt::Key_Return);
    QCOMPARE(Preview(window)->GetPageIndex(), 1);
    QTRY_VERIFY(!slider->isVisible());  // hidden again, as when the mouse leaves it
}

void TestMainWindow::previewMode_goToPage_sliderThumbnailsOff_movesOnlyTheHandle()
{
    // 跳頁時顯示縮圖 turned off: the handle and the page number move.
    settings_->SetSliderThumbnails(false);
    const QString album = Data(QStringLiteral("畫冊"));
    CreateImages(album, {QStringLiteral("001.png"), QStringLiteral("002.png"),
                         QStringLiteral("003.png"), QStringLiteral("004.png")});
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    EnterPreviewIn(window, album, 0);
    QSlider* slider = Slider(window);
    QTest::keyClick(Preview(window), Qt::Key_G, Qt::ControlModifier);
    QVERIFY(slider->hasFocus());
    QTest::keyClick(slider, Qt::Key_3, Qt::KeypadModifier);  // the number pad's keys too
    QCOMPARE(slider->sliderPosition(), 3);
    QCOMPARE(PageNumber(window)->text(), QStringLiteral("Page 3 of 4"));
    QVERIFY(!SliderThumbnails(window)->isVisible());
    // And digits typed with Shift, as on AZERTY keyboards.
    QTest::keyClick(slider, Qt::Key_Right);
    QTest::keyClick(slider, Qt::Key_2, Qt::ShiftModifier);
    QCOMPARE(slider->sliderPosition(), 2);
    QTest::keyClick(slider, Qt::Key_Right);
    QTest::keyClick(slider, Qt::Key_Enter, Qt::KeypadModifier);
    QCOMPARE(Preview(window)->GetPageIndex(), 2);
}

void TestMainWindow::previewMode_goToPage_sliderDragged_letGoStillChoosing()
{
    // Dragged while the keys operate it (docs/milestones/
    // M29.5-tree-jump-redo.md, M29.5-01): let go, the page is not gone to;
    // the keys operate it still from there, until Enter.
    const QString album = Data(QStringLiteral("畫冊"));
    CreateImages(album, {QStringLiteral("001.png"), QStringLiteral("002.png"),
                         QStringLiteral("003.png"), QStringLiteral("004.png")});
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    EnterPreviewIn(window, album, 0);
    QSlider* slider = Slider(window);
    const auto* page_name = window.findChild<ElidedLabel*>(QStringLiteral("pageNameLabel"));
    QTest::keyClick(Preview(window), Qt::Key_G, Qt::ControlModifier);
    QTest::keyClick(slider, Qt::Key_Right);
    PressSliderAtTheEnd(window);
    QVERIFY(slider->isSliderDown());
    QVERIFY(slider->hasFocus());
    QVERIFY(SliderThumbnails(window)->isVisible());
    QCOMPARE(PageNumber(window)->text(), QStringLiteral("Page 4 of 4"));
    QTest::mouseRelease(slider, Qt::LeftButton, Qt::NoModifier,
                        QPoint(slider->width() * 19 / 20, slider->height() / 2));
    QCOMPARE(Preview(window)->GetPageIndex(), 0);
    QVERIFY(SliderThumbnails(window)->isVisible());
    QVERIFY(slider->hasFocus());
    QCOMPARE(PageNumber(window)->text(), QStringLiteral("Page 4 of 4"));
    QVERIFY2(page_name->GetFullText().contains(QLatin1String("Enter")),
             qPrintable(page_name->GetFullText()));
    QTest::keyClick(slider, Qt::Key_Left);
    QCOMPARE(PageNumber(window)->text(), QStringLiteral("Page 3 of 4"));
    QTest::keyClick(slider, Qt::Key_Return);
    QCOMPARE(Preview(window)->GetPageIndex(), 2);
    QVERIFY(!SliderThumbnails(window)->isVisible());
    QCOMPARE(page_name->GetFullText(), QStringLiteral("003.png"));
}

void TestMainWindow::previewMode_goToPage_sliderDraggedEscape_cancelsTheKeysToo()
{
    // Code review (M29.5-01): Esc while the slider is dragged with the keys
    // operating it cancels both, as Esc without the drag: the keys go back
    // to the page, the thumbnails and the hint go, no page is gone to when
    // the button is let go.
    const QString album = Data(QStringLiteral("畫冊"));
    CreateImages(album, {QStringLiteral("001.png"), QStringLiteral("002.png"),
                         QStringLiteral("003.png"), QStringLiteral("004.png")});
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    EnterPreviewIn(window, album, 0);
    auto* slider = static_cast<PageSlider*>(Slider(window));
    const auto* page_name = window.findChild<ElidedLabel*>(QStringLiteral("pageNameLabel"));
    QTest::keyClick(Preview(window), Qt::Key_G, Qt::ControlModifier);
    PressSliderAtTheEnd(window);
    QVERIFY(slider->isSliderDown());
    QVERIFY(slider->IsKeyboardActive());
    QTest::keyClick(slider, Qt::Key_Escape);
    QVERIFY(!slider->IsKeyboardActive());
    QVERIFY(!slider->isSliderDown());
    QVERIFY(!SliderThumbnails(window)->isVisible());
    QCOMPARE(page_name->GetFullText(), QStringLiteral("001.png"));
    QTest::mouseRelease(slider, Qt::LeftButton, Qt::NoModifier,
                        QPoint(slider->width() * 19 / 20, slider->height() / 2));
    QCOMPARE(Preview(window)->GetPageIndex(), 0);
    QVERIFY(!slider->IsKeyboardActive());
}

void TestMainWindow::previewMode_goToPage_otherWindowActive_cancels()
{
    // Another window comes forward (Alt+Tab): cancelled, as with Esc; back in
    // this one, the keys are the page's.
    const QString album = Data(QStringLiteral("畫冊"));
    CreateImages(album, {QStringLiteral("001.png"), QStringLiteral("002.png"),
                         QStringLiteral("003.png"), QStringLiteral("004.png")});
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    EnterPreviewIn(window, album, 1);
    QSlider* slider = Slider(window);
    QTest::keyClick(Preview(window), Qt::Key_G, Qt::ControlModifier);
    QTest::keyClick(slider, Qt::Key_End);

    QDialog other;
    other.show();
    other.activateWindow();
    QVERIFY(QTest::qWaitForWindowActive(&other));
    QCOMPARE(slider->sliderPosition(), 2);
    QVERIFY(!SliderThumbnails(window)->isVisible());
    QCOMPARE(PageNumber(window)->text(), QStringLiteral("Page 2 of 4"));
    other.close();
    window.activateWindow();
    QVERIFY(QTest::qWaitForWindowActive(&window));
    QVERIFY(Preview(window)->hasFocus());
    QCOMPARE(Preview(window)->GetPageIndex(), 1);

    // So when Qt gives the focus back to the slider later: the menu bar,
    // entered with Alt meanwhile, gives it back where it took it from when
    // left with Esc.
    QTest::keyClick(Preview(window), Qt::Key_G, Qt::ControlModifier);
    QTest::keyClick(slider, Qt::Key_Escape);
    slider->setFocus();
    QVERIFY(Preview(window)->hasFocus());
}

void TestMainWindow::previewMode_goToPage_fullScreen_cancels()
{
    // F11 works meanwhile: the window is another size, the thumbnails were
    // laid out for the one before. Cancelled, as with Esc; the keys are the
    // page's. The bottom bar stays, shown in full screen by the layout
    // (docs/milestones/M28-layout.md, 設計重點 3.2; hidden in 1.3.0).
    const QString album = Data(QStringLiteral("畫冊"));
    CreateImages(album, {QStringLiteral("001.png"), QStringLiteral("002.png"),
                         QStringLiteral("003.png"), QStringLiteral("004.png")});
    MainWindow window(*settings_, paths_);
    window.resize(640, 480);  // smaller than the screen of the tests (800×600)
    EnterPreviewIn(window, album, 1);
    QSlider* slider = Slider(window);
    QTest::keyClick(Preview(window), Qt::Key_G, Qt::ControlModifier);
    QTest::keyClick(slider, Qt::Key_End);
    QTest::keyClick(slider, Qt::Key_F11);
    QTRY_VERIFY(window.isFullScreen());
    QTRY_COMPARE(window.size(), window.screen()->geometry().size());  // resized after
    QVERIFY(slider->isVisible());
    QCOMPARE(slider->sliderPosition(), 2);
    QVERIFY(!SliderThumbnails(window)->isVisible());
    QVERIFY(Preview(window)->hasFocus());
    QCOMPARE(Preview(window)->GetPageIndex(), 1);
}

void TestMainWindow::previewMode_goToPage_bottomBarHiddenAgain_cancels()
{
    // The auto-hidden bottom bar shown for the keys is hidden again when the
    // window is maximized: cancelled, and the focus is back where it was (the
    // location field, the Go menu used from there), not on the widget after
    // the slider in the window.
    settings_->SetBarMode(LayoutBar::Bottom, BarMode::AutoHide);
    const QString album = Data(QStringLiteral("畫冊"));
    CreateImages(album, {QStringLiteral("001.png"), QStringLiteral("002.png"),
                         QStringLiteral("003.png"), QStringLiteral("004.png")});
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    EnterPreviewIn(window, album, 1);
    auto* location = window.findChild<QLineEdit*>(QStringLiteral("locationEdit"));
    QTest::mouseClick(location, Qt::LeftButton);
    QVERIFY(location->hasFocus());
    Preview(window)->GetAction(KeyAction::GoToPage)->trigger();
    QSlider* slider = Slider(window);
    QVERIFY(slider->isVisible());
    QVERIFY(slider->hasFocus());
    QTest::keyClick(slider, Qt::Key_End);
    window.showMaximized();
    QVERIFY(!slider->isVisible());
    QVERIFY(IsTopBarShown(window));
    QCOMPARE(slider->sliderPosition(), 2);
    QVERIFY(!SliderThumbnails(window)->isVisible());
    QVERIFY(location->hasFocus());
}

void TestMainWindow::previewMode_goToPage_windowResized_cancels()
{
    // The thumbnails were laid out for the window as it was: cancelled, as
    // with Esc.
    const QString album = Data(QStringLiteral("畫冊"));
    CreateImages(album, {QStringLiteral("001.png"), QStringLiteral("002.png"),
                         QStringLiteral("003.png"), QStringLiteral("004.png")});
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    EnterPreviewIn(window, album, 1);
    QSlider* slider = Slider(window);
    QTest::keyClick(Preview(window), Qt::Key_G, Qt::ControlModifier);
    QTest::keyClick(slider, Qt::Key_End);
    window.resize(900, 700);
    QTRY_VERIFY(!SliderThumbnails(window)->isVisible());
    QCOMPARE(slider->sliderPosition(), 2);
    QVERIFY(Preview(window)->hasFocus());
    QCOMPARE(PageNumber(window)->text(), QStringLiteral("Page 2 of 4"));
}

void TestMainWindow::previewMode_goToPage_fileOperationKeys_doNothing()
{
    // While a page number is typed, the file operations' keys do nothing, as
    // in the location field: Delete does not delete the page shown. The
    // window's other keys work (F11).
    const QString album = Data(QStringLiteral("畫冊"));
    CreateImages(album, {QStringLiteral("001.png"), QStringLiteral("002.png"),
                         QStringLiteral("003.png"), QStringLiteral("004.png")});
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    EnterPreviewIn(window, album, 0);
    QSlider* slider = Slider(window);
    QTest::keyClick(Preview(window), Qt::Key_G, Qt::ControlModifier);
    const auto taken = [slider](Qt::Key key, Qt::KeyboardModifiers modifiers) {
        QKeyEvent override(QEvent::ShortcutOverride, key, modifiers);
        override.ignore();
        QApplication::sendEvent(slider, &override);
        return override.isAccepted();
    };
    QVERIFY(taken(Qt::Key_Delete, Qt::NoModifier));
    QVERIFY(taken(Qt::Key_C, Qt::ControlModifier));
    QVERIFY(taken(Qt::Key_F2, Qt::NoModifier));
    QVERIFY(!taken(Qt::Key_F11, Qt::NoModifier));
    QTest::keyClick(slider, Qt::Key_Delete);
    QVERIFY(slider->hasFocus());
    QVERIFY(QFile::exists(album + QStringLiteral("/001.png")));
}
void TestMainWindow::previewMode_pageSliderPressed_showsThumbnailsAgainstIt()
{
    const QString album = Data(QStringLiteral("畫冊"));
    CreateImages(album, {QStringLiteral("001.png"), QStringLiteral("002.png"),
                         QStringLiteral("003.png"), QStringLiteral("004.png")});
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    EnterPreviewIn(window, album, 0);
    PageSliderPreview* thumbnails = SliderThumbnails(window);
    QVERIFY(!thumbnails->isVisible());  // not while the mouse is only over the slider
    const QRect page = Preview(window)->geometry();

    PressSliderAtTheEnd(window);
    QSlider* slider = Slider(window);
    QVERIFY(slider->isSliderDown());
    QVERIFY(thumbnails->isVisible());
    QCOMPARE(thumbnails->GetTarget(), 3);
    // Over the bottom of the page, against the page slider and as wide as
    // it; the page does not move.
    const QWidget* bar = window.findChild<QWidget*>(QStringLiteral("pageSliderBar"));
    QCOMPARE(thumbnails->geometry().bottom() + 1, bar->y());
    QCOMPARE(thumbnails->x(), 0);
    QCOMPARE(thumbnails->width(), bar->width());
    QCOMPARE(Preview(window)->geometry(), page);
    QCOMPARE(thumbnails->GetTargetSize(),
             PageSliderPreview::TargetSizeFor(
                 window.findChild<QStackedWidget*>(QStringLiteral("views"))->height()));

    // Dragged, they follow; let go, they go and the page is shown.
    slider->setSliderPosition(2);
    QCOMPARE(thumbnails->GetTarget(), 1);
    QCOMPARE(PageNumber(window)->text(), QStringLiteral("Page 2 of 4"));
    QTest::mouseRelease(slider, Qt::LeftButton);
    QVERIFY(!thumbnails->isVisible());
    QCOMPARE(Preview(window)->GetPageIndex(), 1);
}

void TestMainWindow::previewMode_windowResizedWhileDraggingTheSlider_cancelsTheDrag()
{
    // F11 while the slider is dragged (M14-04, M9.5-R1): the drag cancelled,
    // as the keys' operation is (M9.5): the thumbnails go, the page stays,
    // and letting go does nothing.
    const QString album = Data(QStringLiteral("畫冊"));
    CreateImages(album, {QStringLiteral("001.png"), QStringLiteral("002.png"),
                         QStringLiteral("003.png"), QStringLiteral("004.png")});
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    EnterPreviewIn(window, album, 0);
    PageSliderPreview* thumbnails = SliderThumbnails(window);
    PressSliderAtTheEnd(window);
    QSlider* slider = Slider(window);
    QVERIFY(thumbnails->isVisible());
    QVERIFY(slider->isSliderDown());

    window.resize(1000, 1000);
    QTRY_VERIFY(!thumbnails->isVisible());
    QVERIFY(!slider->isSliderDown());
    QCOMPARE(slider->sliderPosition(), 1);
    QTest::mouseRelease(slider, Qt::LeftButton);
    QVERIFY(!thumbnails->isVisible());
    QCOMPARE(Preview(window)->GetPageIndex(), 0);
}

void TestMainWindow::previewMode_escapeWhileDraggingTheSlider_cancelsWithoutLeaving()
{
    const QString album = Data(QStringLiteral("畫冊"));
    CreateImages(album, {QStringLiteral("001.png"), QStringLiteral("002.png"),
                         QStringLiteral("003.png"), QStringLiteral("004.png")});
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    EnterPreviewIn(window, album, 0);
    PressSliderAtTheEnd(window);
    QSlider* slider = Slider(window);
    QCOMPARE(PageNumber(window)->text(), QStringLiteral("Page 4 of 4"));

    QTest::keyClick(Preview(window), Qt::Key_Escape);
    QVERIFY(window.IsPreviewMode());  // not back to the thumbnails
    QVERIFY(!slider->isSliderDown());
    QVERIFY(!SliderThumbnails(window)->isVisible());
    QCOMPARE(slider->value(), 1);  // back at the page shown
    QCOMPARE(PageNumber(window)->text(), QStringLiteral("Page 1 of 4"));
    // The rest of the drag is not followed: letting go goes nowhere.
    QTest::mouseMove(slider, QPoint(slider->width() / 2, slider->height() / 2));
    QTest::mouseRelease(slider, Qt::LeftButton);
    QCOMPARE(Preview(window)->GetPageIndex(), 0);
    QVERIFY(!Preview(window)->IsLoading());
    QCOMPARE(slider->value(), 1);

    // Esc again, without a drag: back to the thumbnails as always.
    QTest::keyClick(Preview(window), Qt::Key_Escape);
    QVERIFY(!window.IsPreviewMode());
}

void TestMainWindow::previewMode_sliderThumbnailsOff_areNotShown()
{
    settings_->SetSliderThumbnails(false);
    const QString album = Data(QStringLiteral("畫冊"));
    CreateImages(album, {QStringLiteral("001.png"), QStringLiteral("002.png"),
                         QStringLiteral("003.png"), QStringLiteral("004.png")});
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    EnterPreviewIn(window, album, 0);
    PressSliderAtTheEnd(window);
    QVERIFY(Slider(window)->isSliderDown());
    QVERIFY(!SliderThumbnails(window)->isVisible());
    QCOMPARE(PageNumber(window)->text(), QStringLiteral("Page 4 of 4"));
    QTest::mouseRelease(Slider(window), Qt::LeftButton);
    QCOMPARE(Preview(window)->GetPageIndex(), 3);
}

void TestMainWindow::previewMode_leftWhileDraggingTheSlider_endsTheDrag()
{
    const QString album = Data(QStringLiteral("畫冊"));
    CreateImages(album, {QStringLiteral("001.png"), QStringLiteral("002.png"),
                         QStringLiteral("003.png"), QStringLiteral("004.png")});
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    EnterPreviewIn(window, album, 0);
    PressSliderAtTheEnd(window);
    QTest::keyClick(Preview(window), Qt::Key_1);  // the thumbnail mode
    QVERIFY(!window.IsPreviewMode());
    QVERIFY(!Slider(window)->isSliderDown());
    QVERIFY(!SliderThumbnails(window)->isVisible());
    QTest::mouseRelease(Slider(window), Qt::LeftButton);
    QVERIFY(!window.IsPreviewMode());
    QCOMPARE(window.findChild<ThumbnailPanel*>()->GetCurrentNode()->name,
             QStringLiteral("001.png"));  // the page seen, not the one dragged to
}

void TestMainWindow::previewMode_goToPageWhileDraggingTheSliderOrOnOnePage_doesNothing()
{
    // While the slider is dragged, it is in use already: the drag goes on.
    const QString album = Data(QStringLiteral("畫冊"));
    CreateImages(album, {QStringLiteral("001.png"), QStringLiteral("002.png"),
                         QStringLiteral("003.png"), QStringLiteral("004.png")});
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    EnterPreviewIn(window, album, 0);
    PressSliderAtTheEnd(window);
    QSlider* slider = Slider(window);
    QVERIFY(slider->isSliderDown());
    QTest::keyClick(Preview(window), Qt::Key_G, Qt::ControlModifier);
    QVERIFY(slider->isSliderDown());
    QVERIFY(!slider->hasFocus());
    QTest::mouseRelease(slider, Qt::LeftButton, Qt::NoModifier,
                        QPoint(slider->width() * 19 / 20, slider->height() / 2));
    QCOMPARE(Preview(window)->GetPageIndex(), 3);

    // One page: nowhere to go.
    const QString single = Data(QStringLiteral("單頁"));
    CreateImages(single, {QStringLiteral("001.png")});
    QTest::keyClick(Preview(window), Qt::Key_Escape);
    QVERIFY(!window.IsPreviewMode());
    EnterPreviewIn(window, single, 0);
    QTest::keyClick(Preview(window), Qt::Key_G, Qt::ControlModifier);
    QVERIFY(!slider->hasFocus());
    QVERIFY(!SliderThumbnails(window)->isVisible());
}

void TestMainWindow::previewMode_otherWindowWhileDraggingTheSlider_endsTheDrag()
{
    // Another window comes forward (a message box, Alt+Tab): the mouse is let
    // go there. Esc in it is its own meanwhile.
    const QString album = Data(QStringLiteral("畫冊"));
    CreateImages(album, {QStringLiteral("001.png"), QStringLiteral("002.png"),
                         QStringLiteral("003.png"), QStringLiteral("004.png")});
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    EnterPreviewIn(window, album, 0);
    PressSliderAtTheEnd(window);
    QSlider* slider = Slider(window);
    QVERIFY(slider->isSliderDown());

    QDialog other;
    QSignalSpy rejected(&other, &QDialog::rejected);
    // Its Esc as the system gives it once that window is active: first as
    // ShortcutOverride, left alone by this window, then, no shortcut of the
    // active window taking it, as a spontaneous key press. Not
    // QTest::keyClick(), nor QApplication::sendEvent(), which makes the event
    // not spontaneous: both try the shortcuts as for the active window, this
    // one, where Esc leaves the preview mode since M26.
    QKeyEvent override(QEvent::ShortcutOverride, Qt::Key_Escape, Qt::NoModifier);
    override.ignore();
    QApplication::sendEvent(&other, &override);
    QVERIFY(!override.isAccepted());
    QKeyEvent press(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
    QSpontaneKeyEvent::setSpontaneous(&press);
    QCoreApplication::instance()->notify(&other, &press);
    QVERIFY(window.IsPreviewMode());
    QCOMPARE(rejected.count(), 1);
    QVERIFY(slider->isSliderDown());

    other.show();
    other.activateWindow();
    QVERIFY(QTest::qWaitForWindowActive(&other));
    QVERIFY(!slider->isSliderDown());
    QVERIFY(!SliderThumbnails(window)->isVisible());
    QCOMPARE(slider->value(), 1);
    QCOMPARE(PageNumber(window)->text(), QStringLiteral("Page 1 of 4"));
    QCOMPARE(Preview(window)->GetPageIndex(), 0);
}

void TestMainWindow::previewMode_relistedWhileDraggingTheSlider_endsTheDrag()
{
    // The folder is listed again (refreshed, or a file operation finished):
    // the pages dragged over are others now.
    const QString album = Data(QStringLiteral("畫冊"));
    CreateImages(album, {QStringLiteral("001.png"), QStringLiteral("002.png"),
                         QStringLiteral("003.png"), QStringLiteral("004.png")});
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    EnterPreviewIn(window, album, 0);
    PressSliderAtTheEnd(window);
    QSlider* slider = Slider(window);
    QVERIFY(slider->isSliderDown());

    CreateImages(album, {QStringLiteral("005.png")});
    QSignalSpy ready(&window.GetNavigator(), &ContentNavigator::ItemsReady);
    window.GetNavigator().Refresh();
    QVERIFY(ready.wait());
    QVERIFY(!slider->isSliderDown());
    QVERIFY(!SliderThumbnails(window)->isVisible());
    QCOMPARE(slider->maximum(), 5);
    QCOMPARE(slider->value(), 1);
    QCOMPARE(PageNumber(window)->text(), QStringLiteral("Page 1 of 5"));
    QTest::mouseRelease(slider, Qt::LeftButton);
    QCOMPARE(Preview(window)->GetPageIndex(), 0);
}

void TestMainWindow::previewMode_wheelOverThePageSlider_turnsThePages()
{
    // M7-05: a page for each step, down the next one, whatever the wheel does
    // over the page (here it zooms). Not while the slider is dragged. A
    // touchpad's swipe turns none (docs/milestones/M29.5-tree-jump-redo.md,
    // M29.5-05).
    settings_->SetPreviewWheelZooms(true);
    const QString album = Data(QStringLiteral("畫冊"));
    CreateImages(album, {QStringLiteral("001.png"), QStringLiteral("002.png"),
                         QStringLiteral("003.png"), QStringLiteral("004.png")});
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    EnterPreviewIn(window, album, 0);
    QSlider* slider = Slider(window);
    const auto wheel = [slider](int delta, quint64 time) {
        const QPointF at(slider->width() / 2.0, slider->height() / 2.0);
        QWheelEvent event(at, slider->mapToGlobal(at), QPoint(), QPoint(0, delta), Qt::NoButton,
                          Qt::NoModifier, Qt::NoScrollPhase, false);
        event.setTimestamp(time);
        QApplication::sendEvent(slider, &event);
    };
    wheel(-120, 1000);  // down
    QCOMPARE(Preview(window)->GetPageIndex(), 1);
    wheel(-240, 2000);  // two steps at once
    QCOMPARE(Preview(window)->GetPageIndex(), 3);
    for (int i = 0; i < 6; ++i) {
        wheel(60, 3000 + 10 * i);  // a touchpad's swipe up: none
    }
    QCOMPARE(Preview(window)->GetPageIndex(), 3);
    wheel(120, 4000);  // up
    QCOMPARE(Preview(window)->GetPageIndex(), 2);
    QVERIFY(!Preview(window)->GetGeometry().IsZoomedManually());

    slider->setSliderDown(true);
    wheel(-120, 5000);
    QCOMPARE(Preview(window)->GetPageIndex(), 2);
    slider->setSliderDown(false);
}

void TestMainWindow::menus_thumbnailMode_showItsItemsOnly()
{
    // docs/milestones/M7-preview-mode.md, 圖 7: the modes and the full screen
    // are new; the preview mode's items are not shown. The image information
    // and the new folder since M10 (docs/milestones/
    // M10-progress-diagnostics.md, 圖 4, M10-03).
    MainWindow window(*settings_, paths_);
    // M30: the programs to open with under opening with the first. The image
    // information a group of its own since M32.5 (docs/milestones/
    // M32.5-interface-structure.md, 工作項目 3).
    QCOMPARE(DisplayedItems(Menu(window, "menuFile")),
             (QStringList{"action_global_open_file", "action_global_open_folder", "|",
                          "action_global_open_externally", "menuOpenWith",
                          "action_global_show_in_explorer", "|", "action_global_new_folder",
                          "action_global_move_to_trash", "action_global_rename", "|",
                          "action_global_show_image_info", "|", "action_global_settings", "|",
                          "action_global_quit"}));
    // The search (M16.6) in the thumbnail mode only. Copying the image with
    // cutting, copying and pasting since M32.5.
    QCOMPARE(
        DisplayedItems(Menu(window, "menuEdit")),
        (QStringList{"action_global_undo", "action_global_redo", "|", "action_global_cut",
                     "action_global_copy", "action_global_paste", "action_global_copy_image", "|",
                     "action_thumbnail_mode_select_all", "|", "action_thumbnail_mode_search"}));
    QCOMPARE(DisplayedItems(Menu(window, "menuView")),
             (QStringList{"action_global_toggle_thumbnail_mode",
                          "action_global_toggle_preview_mode", "action_global_toggle_reading_mode",
                          "|", "menuThumbnailSize", "actionShowFilenames", "|",
                          "action_global_toggle_folder_tree",  // M28.5
                          "action_global_toggle_bookmarks_bar", "action_global_toggle_fullscreen",
                          "action_global_toggle_immersive_mode",  // M28.5 (M28.5-17: here too)
                          "|",
                          "menuSort",  // Group By and the groups' items: for the results
                                       // only (M29-18), groupMenu_viewAndContextMenus_*
                          "|", "action_global_show_error_list", "action_global_refresh"}));
    QCOMPARE(DisplayedItems(Menu(window, "menuGo")),
             (QStringList{"action_global_go_back", "action_global_go_forward",
                          "action_global_go_up", "|", "action_thumbnail_mode_next_folder",
                          "action_thumbnail_mode_previous_folder"}));
    // The bookmarks bar named as the folder tree is (M32.5, 工作項目 3).
    QCOMPARE(Action(window, "action_global_toggle_bookmarks_bar")->text(),
             QStringLiteral("Boo&kmarks Bar"));
    QCOMPARE(Action(window, "action_global_copy_image")->text(), QStringLiteral("Cop&y Image"));
}

void TestMainWindow::menus_previewMode_showItsItemsOnly()
{
    MainWindow window(*settings_, paths_);
    EnterPreviewAt(window, 2);
    QCOMPARE(DisplayedItems(Menu(window, "menuFile")),
             (QStringList{"action_global_open_file", "action_global_open_folder", "|",
                          "action_global_show_in_explorer", "|", "action_global_move_to_trash", "|",
                          "action_global_show_image_info", "|", "action_global_settings", "|",
                          "action_global_quit"}));
    QCOMPARE(
        DisplayedItems(Menu(window, "menuEdit")),
        (QStringList{"action_global_undo", "action_global_redo", "|", "action_global_copy_image"}));
    // In groups since M32.5 (docs/milestones/M32.5-interface-structure.md,
    // 工作項目 3, R2-U110): showing the page, its playing and quality, the
    // bars and the window, the order, the window's lists. Turning in a
    // submenu, as the page's menu has it; showing and hiding the control
    // bars here too (Tab).
    QCOMPARE(DisplayedItems(Menu(window, "menuView")),
             (QStringList{"action_global_toggle_thumbnail_mode",
                          "action_global_toggle_preview_mode",
                          "action_global_toggle_reading_mode",
                          "|",
                          "menuDisplayMode",
                          "action_preview_mode_zoom_in",
                          "action_preview_mode_zoom_out",
                          "menuRotateAndFlip",
                          "|",
                          "menuAnimation",
                          "menuInterpolation",
                          "|",
                          "menuLayout",
                          "action_preview_mode_toggle_control_bars",
                          "action_global_toggle_folder_tree",
                          "action_global_toggle_bookmarks_bar",
                          "action_global_toggle_fullscreen",
                          "action_global_toggle_immersive_mode",
                          "|",
                          "menuSort",
                          "|",
                          "action_global_show_error_list",
                          "action_global_refresh"}));
    QCOMPARE(Menu(window, "menuRotateAndFlip")->title(), QStringLiteral("Rotate and F&lip"));
    QCOMPARE(
        ShownItems(Menu(window, "menuRotateAndFlip")),
        (QStringList{
            "action_preview_mode_rotate_clockwise", "action_preview_mode_rotate_counterclockwise",
            "action_preview_mode_flip_horizontally", "action_preview_mode_flip_vertically"}));
    QCOMPARE(Action(window, "action_preview_mode_toggle_control_bars")->text(),
             QStringLiteral("Show or Hide the &Control Bars"));
    // docs/milestones/M12-animation.md, 圖 3: also on a page that is no
    // animation, playing and the steps grey then.
    QCOMPARE(
        ShownItems(Menu(window, "menuAnimation")),
        (QStringList{"action_preview_mode_toggle_animation", "action_preview_mode_next_frame",
                     "action_preview_mode_previous_frame", "action_preview_mode_speed_up_animation",
                     "action_preview_mode_slow_down_animation",
                     "action_preview_mode_reset_animation_speed", "menuAnimationSpeed",
                     "actionAnimationAutoplay", "actionAnimationLoop"}));
    QCOMPARE(ShownItems(Menu(window, "menuAnimationSpeed")),
             (QStringList{"actionAnimationSpeed0", "actionAnimationSpeed1", "actionAnimationSpeed2",
                          "actionAnimationSpeed3", "actionAnimationSpeed4", "actionAnimationSpeed5",
                          "actionAnimationSpeed6", "actionAnimationSpeed7", "actionAnimationSpeed8",
                          "actionAnimationSpeed9"}));
    QVERIFY(!Action(window, "action_preview_mode_toggle_animation")->isEnabled());
    QCOMPARE(Menu(window, "menuAnimation")->title(), QStringLiteral("A&nimation"));
    // docs/milestones/M11-interpolation.md, 圖 1; named "scaling quality"
    // since M32.5 (docs/milestones/M32.5-interface-structure.md, 待確認問題 6).
    QCOMPARE(ShownItems(Menu(window, "menuInterpolation")),
             (QStringList{"actionInterpolation0", "actionInterpolation1", "actionInterpolation2",
                          "actionInterpolation3", "actionInterpolation4",
                          "action_preview_mode_switch_interpolation"}));
    QCOMPARE(Menu(window, "menuInterpolation")->title(), QStringLiteral("Scaling &Quality"));
    QCOMPARE(Action(window, "actionInterpolation3")->text(),
             QStringLiteral("&High Quality (Bicubic)"));
    QCOMPARE(Action(window, "action_preview_mode_switch_interpolation")->text(),
             QStringLiteral("&Switch Scaling Quality"));
    // With the double page and its shift since M13; shrinking only, the
    // reading direction and auto-rotate since M27 (圖 4).
    QCOMPARE(
        ShownItems(Menu(window, "menuDisplayMode")),
        (QStringList{"action_preview_mode_zoom_original", "actionFitWidth", "actionFitHeight",
                     "action_preview_mode_zoom_fit", "actionCustomScale", "actionShrinkOnly",
                     "action_preview_mode_toggle_double_page",
                     "action_preview_mode_toggle_first_page_single",
                     "action_preview_mode_toggle_wide_page_single",
                     "action_preview_mode_shift_page_pairing",
                     "action_preview_mode_shift_page_pairing_after", "actionRightToLeft",
                     "actionLeftToRight", "actionAutoRotateNone", "actionAutoRotateClockwise",
                     "actionAutoRotateCounterclockwise", "action_preview_mode_switch_display_mode",
                     "action_preview_mode_input_zoom"}));
    // Back to the thumbnails with the going back since M32.5 (工作項目 3), with
    // its key (Esc) as the page's menu says it.
    QCOMPARE(
        DisplayedItems(Menu(window, "menuGo")),
        (QStringList{"action_global_go_back", "action_global_go_forward", "action_global_go_up",
                     "actionBackToThumbnails", "|", "action_preview_mode_next_image",
                     "action_preview_mode_previous_image", "action_preview_mode_first_image",
                     "action_preview_mode_last_image", "action_preview_mode_go_to_page", "|",
                     "action_preview_mode_next_folder", "action_preview_mode_previous_folder"}));
    emit Menu(window, "menuGo")->aboutToShow();
    // The key as the system writes it (on macOS ⎋, M32.5-06).
    QCOMPARE(Action(window, "actionBackToThumbnails")->text(),
             QStringLiteral("Back to &Thumbnails\t") +
                 QKeySequence(Qt::Key_Escape).toString(QKeySequence::NativeText));
    QCOMPARE(Action(window, "action_preview_mode_next_image")->text(),
             QStringLiteral("&Next Page"));
    QCOMPARE(Action(window, "action_preview_mode_previous_image")->text(),
             QStringLiteral("&Previous Page"));
    QCOMPARE(Action(window, "action_preview_mode_next_folder")->text(),
             QStringLiteral("Next F&older"));

    // Back in the thumbnail mode, its own again.
    QTest::keyClick(Preview(window), Qt::Key_Escape);
    QVERIFY(ShownItems(Menu(window, "menuEdit")).contains(QStringLiteral("action_global_cut")));
    QVERIFY(ShownItems(Menu(window, "menuView")).contains(QStringLiteral("menuThumbnailSize")));
    QVERIFY(!ShownItems(Menu(window, "menuView")).contains(QStringLiteral("menuDisplayMode")));
    QVERIFY(!ShownItems(Menu(window, "menuView")).contains(QStringLiteral("menuInterpolation")));
    QVERIFY(!ShownItems(Menu(window, "menuView")).contains(QStringLiteral("menuAnimation")));
    QCOMPARE(ShownItems(Menu(window, "menuGo")).size(), 5);  // with the folders (M9.5)
}

void TestMainWindow::goMenu_readingDirection_keepsTheItemsAndTheirKeys()
{
    // The reading direction is the order of the content only: the next page
    // and folder are the same items, with the same keys (M7-02).
    MainWindow window(*settings_, paths_);
    EnterPreviewAt(window, 2);
    const QStringList items = ShownItems(Menu(window, "menuGo"));
    Action(window, "actionLeftToRight")->trigger();
    QCOMPARE(Preview(window)->GetReadingDirection(), ReadingDirection::LeftToRight);
    QVERIFY(Action(window, "actionLeftToRight")->isChecked());
    QVERIFY(!Action(window, "actionRightToLeft")->isChecked());
    QCOMPARE(ShownItems(Menu(window, "menuGo")), items);
    // The keys of M26.5 (設計重點 3).
    QCOMPARE(Action(window, "action_preview_mode_next_image")->shortcut(),
             QKeySequence(Qt::Key_PageDown));
    QCOMPARE(Action(window, "action_preview_mode_next_folder")->shortcut(),
             QKeySequence(Qt::ALT | Qt::Key_Down));
}

void TestMainWindow::displayModeMenu_newItems_inTheOrderOfFigure4()
{
    // docs/milestones/M27-display-and-switching.md, 圖 4: 「只縮小，不放大」
    // after the five display modes; the reading direction and auto-rotate
    // under titles of their own, the choice checked. The toolbar's button the
    // same; the View menu has the reading direction there only (負責人,
    // 2026-12-11). Each letter once.
    MainWindow window(*settings_, paths_);
    EnterPreviewAt(window, 2);
    const QMenu* menu = Menu(window, "menuDisplayMode");
    QStringList items;
    for (const QAction* action : menu->actions()) {
        if (action->isSeparator()) {
            items << (action->text().isEmpty() ? QStringLiteral("|")
                                               : QStringLiteral("[%1]").arg(action->text()));
        } else {
            items << action->objectName();
        }
    }
    QCOMPARE(items, (QStringList{"action_preview_mode_zoom_original",
                                 "actionFitWidth",
                                 "actionFitHeight",
                                 "action_preview_mode_zoom_fit",
                                 "actionCustomScale",
                                 "actionShrinkOnly",
                                 "|",
                                 "action_preview_mode_toggle_double_page",
                                 "action_preview_mode_toggle_first_page_single",
                                 "action_preview_mode_toggle_wide_page_single",
                                 "action_preview_mode_shift_page_pairing",
                                 "action_preview_mode_shift_page_pairing_after",
                                 "[Reading Direction]",
                                 "actionRightToLeft",
                                 "actionLeftToRight",
                                 "[Auto-Rotate]",
                                 "actionAutoRotateNone",
                                 "actionAutoRotateClockwise",
                                 "actionAutoRotateCounterclockwise",
                                 "|",
                                 "action_preview_mode_switch_display_mode",
                                 "action_preview_mode_input_zoom"}));
    // As set: right to left, no rotation, enlarged.
    QVERIFY(Action(window, "actionRightToLeft")->isChecked());
    QVERIFY(!Action(window, "actionLeftToRight")->isChecked());
    QVERIFY(Action(window, "actionAutoRotateNone")->isChecked());
    QVERIFY(!Action(window, "actionAutoRotateClockwise")->isChecked());
    QVERIFY(!Action(window, "actionShrinkOnly")->isChecked());
    QSet<QChar> letters;
    for (const QAction* action : menu->actions()) {
        if (!action->isSeparator()) {
            const QChar letter = MnemonicOf(action->text());
            QVERIFY2(!letter.isNull() && !letters.contains(letter), qPrintable(action->text()));
            letters.insert(letter);
        }
    }
    const QMenu* button_menu =
        window.findChild<QToolButton*>(QStringLiteral("displayModeButton"))->menu();
    QCOMPARE(button_menu->actions(), menu->actions());
    QVERIFY(Menu(window, "menuReadingDirection") == nullptr);
    // The titles drawn in either menu (MenuSection): the theme's style sheet
    // draws a separator's line only.
    for (const QMenu* shown : {menu, button_menu}) {
        QStringList titles;
        for (const QWidget* title : shown->findChildren<QWidget*>(
                 QStringLiteral("menuSectionTitle"), Qt::FindDirectChildrenOnly)) {
            titles << title->accessibleName();
        }
        titles.sort();
        QCOMPARE(titles, (QStringList{"Auto-Rotate", "Reading Direction"}));
    }
}

void TestMainWindow::displayModeMenu_shrinkOnly_theSettingOfBothModes()
{
    // 設計重點 9.2, 9.3: the setting itself, as in the settings: saved and
    // applied at once, to both modes; the page width's menu has the same item
    // after the widths (圖 5). Changed in the settings, the item follows.
    const QString album = Data(QStringLiteral("畫冊"));
    CreateImages(album, {QStringLiteral("001.png"), QStringLiteral("002.png")});
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    EnterPreviewIn(window, album, 0);
    QAction* shrink_only = Action(window, "actionShrinkOnly");
    QVERIFY(shrink_only->isCheckable());
    shrink_only->trigger();
    QVERIFY(shrink_only->isChecked());
    QVERIFY(settings_->GetShrinkOnly());
    QVERIFY(Preview(window)->IsShrinkOnly());
    QVERIFY(Reading(window)->IsShrinkOnly());
    QTRY_VERIFY(SavedSettings()->GetShrinkOnly());
    const QList<QAction*> widths = Menu(window, "menuPageWidth")->actions();
    const qsizetype at = widths.indexOf(shrink_only);
    QVERIFY(at > 0 && at + 1 < widths.size());
    QCOMPARE(widths.at(at - 1), Action(window, "actionPageWidth50"));
    QVERIFY(widths.at(at + 1)->isSeparator());
    QCOMPARE(window.findChild<QToolButton*>(QStringLiteral("pageWidthButton"))->menu()->actions(),
             widths);
    Action(window, "action_global_toggle_reading_mode")->trigger();
    QTRY_VERIFY(window.IsReadingMode());
    shrink_only->trigger();
    QVERIFY(!shrink_only->isChecked());
    QVERIFY(!settings_->GetShrinkOnly());
    QVERIFY(!Preview(window)->IsShrinkOnly());
    QVERIFY(!Reading(window)->IsShrinkOnly());
    ChangeSettings(window, [](QWidget& dialog) {
        auto* check = dialog.findChild<QCheckBox*>(QStringLiteral("shrinkOnlyCheck"));
        QVERIFY(check != nullptr);
        check->setChecked(true);
    });
    QVERIFY(shrink_only->isChecked());
    QVERIFY(Reading(window)->IsShrinkOnly());
    QVERIFY(Preview(window)->IsShrinkOnly());
}

void TestMainWindow::displayModeMenu_directionAndAutoRotate_savedAndApplied()
{
    // 設計重點 9.1, 9.3: chosen in the menu, the setting itself, saved and
    // applied at once (the reading direction was so in the View menu, M7);
    // chosen in the settings, the menu follows.
    MainWindow window(*settings_, paths_);
    EnterPreviewAt(window, 2);
    Action(window, "actionAutoRotateClockwise")->trigger();
    QVERIFY(Action(window, "actionAutoRotateClockwise")->isChecked());
    QVERIFY(!Action(window, "actionAutoRotateNone")->isChecked());
    QCOMPARE(settings_->GetAutoRotation(), AutoRotation::Clockwise);
    QCOMPARE(Preview(window)->GetAutoRotation(), AutoRotation::Clockwise);
    QTRY_COMPARE(SavedSettings()->GetAutoRotation(), AutoRotation::Clockwise);
    Action(window, "actionLeftToRight")->trigger();
    QCOMPARE(settings_->GetReadingDirection(), ReadingDirection::LeftToRight);
    QCOMPARE(Preview(window)->GetReadingDirection(), ReadingDirection::LeftToRight);
    ChangeSettings(window, [](QWidget& dialog) {
        auto* rotate = dialog.findChild<QComboBox*>(QStringLiteral("autoRotateCombo"));
        auto* direction = dialog.findChild<QComboBox*>(QStringLiteral("readingDirectionCombo"));
        QVERIFY(rotate != nullptr && direction != nullptr);
        rotate->setCurrentIndex(rotate->findData(static_cast<int>(AutoRotation::Counterclockwise)));
        direction->setCurrentIndex(
            direction->findData(static_cast<int>(ReadingDirection::RightToLeft)));
    });
    QVERIFY(Action(window, "actionAutoRotateCounterclockwise")->isChecked());
    QVERIFY(!Action(window, "actionAutoRotateClockwise")->isChecked());
    QVERIFY(Action(window, "actionRightToLeft")->isChecked());
    QCOMPARE(Preview(window)->GetAutoRotation(), AutoRotation::Counterclockwise);
}

void TestMainWindow::menus_nextAndPreviousPage_sayPageDownAndUp()
{
    // M26.5 (設計重點 3.1): the Go menu's and the context menu's next and
    // previous page are the actions they were, with PageDown and PageUp:
    // → and ← are "Turn Page Left to Right" and "Turn Page Right to Left",
    // in no menu.
    MainWindow window(*settings_, paths_);
    EnterPreviewAt(window, 2);
    QCOMPARE(Action(window, "action_preview_mode_next_image")->shortcut(),
             QKeySequence(Qt::Key_PageDown));
    QCOMPARE(Action(window, "action_preview_mode_previous_image")->shortcut(),
             QKeySequence(Qt::Key_PageUp));
    QCOMPARE(Action(window, "action_preview_mode_turn_page_right")->shortcut(),
             QKeySequence(Qt::Key_Right));
    QCOMPARE(Action(window, "action_preview_mode_turn_page_left")->shortcut(),
             QKeySequence(Qt::Key_Left));
    const std::unique_ptr<QMenu> context(window.CreatePreviewContextMenu());
    for (const QStringList& items :
         {ShownItems(Menu(window, "menuGo")), ShownItems(context.get())}) {
        QVERIFY2(items.contains(QStringLiteral("action_preview_mode_next_image")),
                 qPrintable(items.join(u' ')));
        QVERIFY(items.contains(QStringLiteral("action_preview_mode_previous_image")));
        QVERIFY(!items.contains(QStringLiteral("action_preview_mode_turn_page_right")));
        QVERIFY(!items.contains(QStringLiteral("action_preview_mode_turn_page_left")));
    }
}

void TestMainWindow::folderKeys_altDownAndUp_theFoldersInEachMode()
{
    // M26.5 (設計重點 3.3, M26.5-02): Alt+↓ and Alt+↑, global, go to the next
    // and the previous folder in the three modes; Ctrl+→ and Ctrl+←, their
    // keys in 1.1.0, and Ctrl+↓ and Ctrl+↑ no longer do.
    const QString series = Data(QStringLiteral("系列"));
    const QString first = series + QStringLiteral("/第1卷");
    const QString second = series + QStringLiteral("/第2卷");
    CreateImages(first, {QStringLiteral("001.png"), QStringLiteral("002.png")});
    CreateImages(second, {QStringLiteral("001.png"), QStringLiteral("002.png")});
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    // The keys pressed in view, whose mode's actions are named with mode.
    const auto check = [&window, &first, &second](QWidget* view, const QByteArray& mode) {
        QSignalSpy next(Action(window, ("action_" + mode + "_next_folder").constData()),
                        &QAction::triggered);
        QSignalSpy previous(Action(window, ("action_" + mode + "_previous_folder").constData()),
                            &QAction::triggered);
        for (const Qt::Key key : {Qt::Key_Right, Qt::Key_Left, Qt::Key_Down, Qt::Key_Up}) {
            QTest::keyClick(view, key, Qt::ControlModifier);
        }
        QCOMPARE(next.count(), 0);
        QCOMPARE(previous.count(), 0);
        QCOMPARE(window.GetNavigator().GetLocation().host, first);
        QSignalSpy ready(&window.GetNavigator(), &ContentNavigator::ItemsReady);
        QTest::keyClick(view, Qt::Key_Down, Qt::AltModifier);
        QCOMPARE(next.count(), 1);
        QVERIFY(ready.wait());
        QCOMPARE(window.GetNavigator().GetLocation().host, second);
        QTest::keyClick(view, Qt::Key_Up, Qt::AltModifier);
        QCOMPARE(previous.count(), 1);
        QVERIFY(ready.wait());
        QCOMPARE(window.GetNavigator().GetLocation().host, first);
    };

    NavigateAndWait(window, first);
    ShowWithFocusInList(window);
    check(List(window), "thumbnail_mode");
    if (QTest::currentTestFailed()) {
        return;
    }
    EnterPreviewIn(window, first, 0);
    check(Preview(window), "preview_mode");
    if (QTest::currentTestFailed()) {
        return;
    }
    Action(window, "action_global_toggle_reading_mode")->trigger();
    QTRY_VERIFY(window.IsReadingMode());
    check(Reading(window), "reading_mode");
}

void TestMainWindow::folderKeys_altDownAndUpInTheSearchField_goThereAndCloseTheSearch()
{
    // M26.5-02 (實作時的決定 26): in the thumbnail mode's search field Alt+↓
    // and Alt+↑ go to the folder on every platform, the search closing as the
    // location changes (M16.6). The search bar takes ↓ and ↑ alone; the
    // field neither, as Qt's line edit leaves Alt+↓ and Alt+↑ to the
    // shortcuts (on macOS, the moves to the end and the start of a block).
    const QString series = Data(QStringLiteral("系列"));
    const QString first = series + QStringLiteral("/第1卷");
    const QString second = series + QStringLiteral("/第2卷");
    CreateImages(first, {QStringLiteral("001.png")});
    CreateImages(second, {QStringLiteral("001.png")});
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    NavigateAndWait(window, first);
    ShowWithFocusInList(window);
    auto* panel = window.findChild<ThumbnailPanel*>();
    QSignalSpy ready(&window.GetNavigator(), &ContentNavigator::ItemsReady);
    struct Press {
        Qt::Key key;
        QString folder;
    };
    for (const Press& press : {Press{Qt::Key_Down, second}, Press{Qt::Key_Up, first}}) {
        panel->OpenSearch();
        QTRY_VERIFY(panel->GetSearchField()->hasFocus());
        QTest::keyClicks(panel->GetSearchField(), QStringLiteral("001"));
        QVERIFY(panel->IsFiltered());
        QTest::keyClick(panel->GetSearchField(), press.key, Qt::AltModifier);
        QVERIFY(ready.wait());
        QCOMPARE(window.GetNavigator().GetLocation().host, press.folder);
        QVERIFY(!panel->IsSearchOpen());
        QVERIFY(!panel->IsFiltered());
    }
}

void TestMainWindow::menus_globalKeysChanged_theThreeModesShowThem()
{
    // M26.5 (設計重點 5): zooming and the folders are each mode's own actions
    // in the menus (Go, Zoom, Page Width, Thumbnail Size), with the global
    // keys: changed once, the three modes' say the new ones; reset, the
    // defaults again.
    MainWindow window(*settings_, paths_);
    KeyboardShortcutManager& shortcuts = window.GetShortcuts();
    const QList<std::tuple<KeyAction, QByteArray, QKeySequence, QKeySequence>> actions{
        {KeyAction::ZoomIn, "zoom_in", QKeySequence(Qt::Key_F6),
         QKeySequence(Qt::CTRL | Qt::Key_Equal)},
        {KeyAction::ZoomOut, "zoom_out", QKeySequence(Qt::Key_F7),
         QKeySequence(Qt::CTRL | Qt::Key_Minus)},
        {KeyAction::NextFolder, "next_folder", QKeySequence(Qt::Key_F8),
         QKeySequence(Qt::ALT | Qt::Key_Down)},
        {KeyAction::PreviousFolder, "previous_folder", QKeySequence(Qt::Key_F9),
         QKeySequence(Qt::ALT | Qt::Key_Up)},
    };
    const auto check = [&window, &actions](bool changed) {
        for (const QByteArray& mode : {QByteArray("thumbnail_mode"), QByteArray("preview_mode"),
                                       QByteArray("reading_mode")}) {
            for (const auto& [action, name, key, default_key] : actions) {
                const QByteArray object_name = "action_" + mode + "_" + name;
                const QAction* item = Action(window, object_name.constData());
                QVERIFY2(item != nullptr, object_name.constData());
                QCOMPARE(item->shortcut(), changed ? key : default_key);
            }
        }
    };
    for (const auto& [action, name, key, default_key] : actions) {
        QVERIFY(shortcuts.SetShortcuts(KeyContext::Global, action, {key}));
    }
    check(true);
    if (QTest::currentTestFailed()) {
        return;
    }
    shortcuts.ResetToDefaults();
    check(false);
}

void TestMainWindow::arrowKeys_setting_thePreviewModesOnly()
{
    // M26.5 (設計重點 3.2, 3.4): viewer.arrow_keys turns the preview mode's
    // pages by → and ←, and by a mouse button set to turn the page right or
    // left, applied with the other settings; in the reading mode → and ← are
    // the next and the previous page whatever it is.
    settings_->SetArrowKeyTurn(ArrowKeyTurn::LeftNext);
    settings_->SetMouseAction(KeyContext::PreviewMode, MouseInput::MiddleClick,
                              KeyAction::TurnPageRight);
    const QString album = Data(QStringLiteral("畫冊"));
    CreateImages(album,
                 {QStringLiteral("001.png"), QStringLiteral("002.png"), QStringLiteral("003.png")});
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    EnterPreviewIn(window, album, 1);
    PreviewPanel* preview = Preview(window);
    QCOMPARE(preview->GetArrowKeyTurn(), ArrowKeyTurn::LeftNext);
    QTest::keyClick(preview, Qt::Key_Left);
    QTRY_COMPARE(preview->GetPageIndex(), 2);
    QTest::keyClick(preview, Qt::Key_Right);
    QTRY_COMPARE(preview->GetPageIndex(), 1);
    QWidget* page = preview->viewport();
    QTest::mouseClick(page, Qt::MiddleButton, {}, page->rect().center());
    QTRY_COMPARE(preview->GetPageIndex(), 0);  // right: the previous page

    Action(window, "action_global_toggle_reading_mode")->trigger();
    QTRY_VERIFY(window.IsReadingMode());
    QSignalSpy next(Action(window, "action_reading_mode_next_image"), &QAction::triggered);
    QSignalSpy back(Action(window, "action_reading_mode_previous_image"), &QAction::triggered);
    QTest::keyClick(Reading(window), Qt::Key_Right);
    QTest::keyClick(Reading(window), Qt::Key_Left);
    QCOMPARE(next.count(), 1);
    QCOMPARE(back.count(), 1);

    settings_->SetArrowKeyTurn(ArrowKeyTurn::ByReadingDirection);
    window.ApplySettings();
    QCOMPARE(preview->GetArrowKeyTurn(), ArrowKeyTurn::ByReadingDirection);
}

void TestMainWindow::viewMenu_modeItems_checkTheModeShown()
{
    MainWindow window(*settings_, paths_);
    QVERIFY(Action(window, "action_global_toggle_thumbnail_mode")->isChecked());
    QVERIFY(!Action(window, "action_global_toggle_preview_mode")->isChecked());
    EnterPreviewAt(window, 2);
    QVERIFY(!Action(window, "action_global_toggle_thumbnail_mode")->isChecked());
    QVERIFY(Action(window, "action_global_toggle_preview_mode")->isChecked());
    QTest::keyClick(Preview(window), Qt::Key_Escape);
    QVERIFY(Action(window, "action_global_toggle_thumbnail_mode")->isChecked());

    // No images: the thumbnail mode stays, and stays checked.
    NavigateAndWait(window, data_->path());
    Action(window, "action_global_toggle_preview_mode")->trigger();
    QVERIFY(!window.IsPreviewMode());
    QVERIFY(Action(window, "action_global_toggle_thumbnail_mode")->isChecked());
    QVERIFY(!Action(window, "action_global_toggle_preview_mode")->isChecked());
}

void TestMainWindow::displayModeMenu_followsAndSetsTheDisplayMode()
{
    MainWindow window(*settings_, paths_);
    EnterPreviewAt(window, 2);
    QVERIFY(Action(window, "action_preview_mode_zoom_fit")->isChecked());  // fit in the window
    QTest::keyClick(Preview(window), Qt::Key_M);  // the next mode: the custom scale (M14)
    QCOMPARE(Preview(window)->GetDisplayMode(), DisplayMode::CustomScale);
    QVERIFY(Action(window, "actionCustomScale")->isChecked());
    QVERIFY(!Action(window, "action_preview_mode_zoom_fit")->isChecked());
    Action(window, "actionFitHeight")->trigger();
    QCOMPARE(Preview(window)->GetDisplayMode(), DisplayMode::FitHeight);
    QVERIFY(Action(window, "actionFitHeight")->isChecked());
    QVERIFY(!Action(window, "actionCustomScale")->isChecked());
}

void TestMainWindow::previewContextMenu_hasTheViewingItems()
{
    // docs/milestones/M7-preview-mode.md, 圖 7; the image information since
    // M10 (docs/milestones/M10-progress-diagnostics.md, 圖 4); the folders
    // beside, rotating and flipping, the reading mode and bookmarking since
    // M27 (docs/milestones/M27-display-and-switching.md, 圖 6).
    MainWindow window(*settings_, paths_);
    EnterPreviewAt(window, 2);
    const std::unique_ptr<QMenu> menu(window.CreatePreviewContextMenu());
    // The modes a group of their own since M32.5 (docs/milestones/
    // M32.5-interface-structure.md, 工作項目 3), as the reading mode's.
    QCOMPARE(DisplayedItems(menu.get()),
             (QStringList{"action_preview_mode_next_image", "action_preview_mode_previous_image",
                          "action_preview_mode_next_folder", "action_preview_mode_previous_folder",
                          "|", "menuDisplayMode", "menuRotateAndFlip",
                          "action_global_toggle_fullscreen", "|", "actionToReadingMode",
                          "actionBackToThumbnails", "|", "action_global_add_bookmark",
                          "action_global_show_in_explorer", "action_global_copy_image",
                          "action_global_show_image_info", "|", "action_global_move_to_trash"}));
    Action(window, "actionBackToThumbnails")->trigger();
    QVERIFY(!window.IsPreviewMode());
}

void TestMainWindow::contextMenus_backToThumbnails_showsTheKeyOfLeaving()
{
    // M26: the first key of leaving the mode, as the shortcuts are now (Esc,
    // fixed before); none without one.
    MainWindow window(*settings_, paths_);
    EnterPreviewAt(window, 2);
    const auto key_shown = [&window](KeyContext context) {
        const std::unique_ptr<QMenu> menu(context == KeyContext::PreviewMode
                                              ? window.CreatePreviewContextMenu()
                                              : window.CreateReadingContextMenu());
        const QString text = Action(window, "actionBackToThumbnails")->text();
        return text.contains(u'\t') ? text.section(u'\t', 1) : QString();
    };
    QCOMPARE(key_shown(KeyContext::PreviewMode),
             QKeySequence(Qt::Key_Escape).toString(QKeySequence::NativeText));
    KeyboardShortcutManager& shortcuts = window.GetShortcuts();
    QVERIFY(shortcuts.SetShortcuts(KeyContext::PreviewMode, KeyAction::LeaveMode,
                                   {QKeySequence(Qt::Key_Q), QKeySequence(Qt::Key_Escape)}));
    QVERIFY(shortcuts.SetShortcuts(KeyContext::ReadingMode, KeyAction::LeaveMode,
                                   {QKeySequence(Qt::Key_X)}));
    QCOMPARE(key_shown(KeyContext::PreviewMode), QStringLiteral("Q"));
    QCOMPARE(key_shown(KeyContext::ReadingMode), QStringLiteral("X"));
    QVERIFY(shortcuts.SetShortcuts(KeyContext::PreviewMode, KeyAction::LeaveMode, {}));
    QCOMPARE(key_shown(KeyContext::PreviewMode), QString());
    QCOMPARE(Action(window, "actionBackToThumbnails")->text(),
             MainWindow::tr("Back to &Thumbnails"));
}

void TestMainWindow::previewContextMenu_animation_hasPlayOrPause()
{
    // docs/milestones/M12-animation.md, 介面: after going back to the
    // thumbnails, on an animation only (M7's decision).
    const QString album = Data(QStringLiteral("動畫"));
    CreateAnimation(album);
    MainWindow window(*settings_, paths_);
    EnterPreviewIn(window, album, 0);
    const std::unique_ptr<QMenu> menu(window.CreatePreviewContextMenu());
    // With showing the page since M32.5 (docs/milestones/
    // M32.5-interface-structure.md, 工作項目 3), not after the modes.
    QCOMPARE(
        DisplayedItems(menu.get()),
        (QStringList{"action_preview_mode_next_image", "action_preview_mode_previous_image",
                     "action_preview_mode_next_folder", "action_preview_mode_previous_folder", "|",
                     "menuDisplayMode", "menuRotateAndFlip", "action_preview_mode_toggle_animation",
                     "action_global_toggle_fullscreen", "|", "actionToReadingMode",
                     "actionBackToThumbnails", "|", "action_global_add_bookmark",
                     "action_global_show_in_explorer", "action_global_copy_image",
                     "action_global_show_image_info", "|", "action_global_move_to_trash"}));
}

void TestMainWindow::previewContextMenu_closedByALeftPressOnThePage_pressNotGivenAgain()
{
    // M23 (the full review): on Windows, Qt gives the press that closes a
    // popup again to what is under it; on the page, the click turned it.
    // The left button's there is not given again, also from the submenu;
    // elsewhere (the toolbar) it is, and the right button's (a menu where it
    // is). Offscreen nothing is given again: the menu's attribute says.
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    EnterPreviewAt(window, 2);
    const int page = Preview(window)->GetPageIndex();
    QWidget* view = Preview(window)->viewport();
    const QPoint middle = view->mapToGlobal(view->rect().center());
    const QPoint on_page = view->mapToGlobal(QPoint(view->width() * 3 / 4, 10));  // above it
    QToolBar* toolbar = ToolBar(window);
    const QPoint on_toolbar =
        toolbar->mapToGlobal(QPoint(toolbar->width() - 5, toolbar->height() / 2));
    // 1 given again, 0 not; -1 when the menu could not be pressed there.
    const auto given_again = [&window, middle](QPoint global, Qt::MouseButton button,
                                               bool from_submenu) {
        const std::unique_ptr<QMenu> menu(window.CreatePreviewContextMenu(middle));
        menu->popup(middle);
        QMenu* pressed = menu.get();
        if (from_submenu) {
            pressed = window.findChild<QMenu*>(QStringLiteral("menuDisplayMode"));
            menu->setActiveAction(pressed->menuAction());  // opens it
            if (!pressed->isVisible()) {
                return -1;
            }
        }
        const QPoint at = pressed->mapFromGlobal(global);
        if (pressed->rect().contains(at) || menu->rect().contains(menu->mapFromGlobal(global))) {
            return -1;  // not outside the menus
        }
        QTest::mousePress(pressed, button, {}, at);
        const bool again = !menu->testAttribute(Qt::WA_NoMouseReplay);
        QTest::mouseRelease(pressed, button, {}, at);
        return again ? 1 : 0;
    };
    QCOMPARE(given_again(on_page, Qt::LeftButton, false), 0);
    QCOMPARE(given_again(on_toolbar, Qt::LeftButton, false), 1);
    QCOMPARE(given_again(on_page, Qt::RightButton, false), 1);
    QCOMPARE(given_again(on_page, Qt::LeftButton, true), 0);
    QCOMPARE(Preview(window)->GetPageIndex(), page);
}

void TestMainWindow::previewContextMenu_newItems_theMenusActionsWithTheirKeys()
{
    // docs/milestones/M27-display-and-switching.md, 設計重點 10.3: the menus'
    // actions with their keys, as 圖 6 has them: the Go menu's folders, the
    // View menu's rotating and flipping (in a submenu, its letter its own),
    // the Bookmarks menu's. The reading mode as the View menu has it, with
    // its key: the menu's own, unchecked, as the reading mode's preview mode
    // (M14).
    MainWindow window(*settings_, paths_);
    EnterPreviewAt(window, 2);
    const std::unique_ptr<QMenu> menu(window.CreatePreviewContextMenu());
    const auto key = [&window](const char* name) {
        return Action(window, name)->shortcut().toString(QKeySequence::PortableText);
    };
    const auto in_menu = [&window](const char* menu_name, const char* name) {
        return Menu(window, menu_name)->actions().contains(Action(window, name));
    };
    QCOMPARE(key("action_preview_mode_next_folder"), QStringLiteral("Alt+Down"));
    QCOMPARE(key("action_preview_mode_previous_folder"), QStringLiteral("Alt+Up"));
    QVERIFY(in_menu("menuGo", "action_preview_mode_next_folder"));
    QVERIFY(in_menu("menuGo", "action_preview_mode_previous_folder"));
    // The View menu's since M32.5 (docs/milestones/
    // M32.5-interface-structure.md, 工作項目 3): among the page menu's items.
    const QMenu* turning = nullptr;
    for (const QAction* action : menu->actions()) {
        if (action->menu() != nullptr &&
            action->menu()->objectName() == QLatin1String("menuRotateAndFlip")) {
            turning = action->menu();
        }
    }
    QVERIFY(turning != nullptr);
    QCOMPARE(ShownItems(turning), (QStringList{"action_preview_mode_rotate_clockwise",
                                               "action_preview_mode_rotate_counterclockwise",
                                               "action_preview_mode_flip_horizontally",
                                               "action_preview_mode_flip_vertically"}));
    QCOMPARE(key("action_preview_mode_rotate_clockwise"), QStringLiteral("R"));
    QCOMPARE(key("action_preview_mode_rotate_counterclockwise"), QStringLiteral("Shift+R"));
    QCOMPARE(key("action_preview_mode_flip_horizontally"), QStringLiteral("H"));
    QCOMPARE(key("action_preview_mode_flip_vertically"), QStringLiteral("V"));
    // The View menu's submenu itself (M32.5, 工作項目 3).
    QVERIFY(Menu(window, "menuView")->actions().contains(turning->menuAction()));
    const QChar letter = MnemonicOf(turning->title());
    QVERIFY(!letter.isNull());
    for (const QAction* action : menu->actions()) {
        QVERIFY2(action == turning->menuAction() || MnemonicOf(action->text()) != letter,
                 qPrintable(QStringLiteral("%1: %2").arg(letter).arg(action->text())));
    }
    QCOMPARE(key("action_global_add_bookmark"), QStringLiteral("Ctrl+D"));
    QVERIFY(OpenBookmarksMenu(window)->actions().contains(
        Action(window, "action_global_add_bookmark")));
    const QAction* to_reading = Action(window, "actionToReadingMode");
    QCOMPARE(to_reading->text(),
             Action(window, "action_global_toggle_reading_mode")->text() + QStringLiteral("\t3"));
    QVERIFY(!to_reading->isCheckable());
}

void TestMainWindow::previewContextMenu_newItems_doWhatTheMenusDo()
{
    // 設計重點 10.3: chosen in the menu, each does what the menus' does:
    // rotating and flipping the page shown, bookmarking the location, the
    // folders beside (the mode staying), the reading mode at the page.
    const QString series = Data(QStringLiteral("系列"));
    const QString first = series + QStringLiteral("/第1卷");
    const QString second = series + QStringLiteral("/第2卷");
    CreateImages(first, {QStringLiteral("001.png"), QStringLiteral("002.png")});
    CreateImages(second, {QStringLiteral("001.png"), QStringLiteral("002.png")});
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    EnterPreviewIn(window, first, 1);
    // A menu of its own each time, as for each right click.
    const auto choose = [&window](const char* name) {
        const std::unique_ptr<QMenu> menu(window.CreatePreviewContextMenu());
        QAction* item = ItemOf(menu.get(), QLatin1String(name));
        QVERIFY2(item != nullptr && item->isEnabled(), name);
        item->trigger();
    };
    choose("action_preview_mode_rotate_clockwise");
    QCOMPARE(Preview(window)->GetGeometry().GetRotation(), 1);
    choose("action_preview_mode_rotate_counterclockwise");
    QCOMPARE(Preview(window)->GetGeometry().GetRotation(), 0);
    choose("action_preview_mode_flip_horizontally");
    QVERIFY(Preview(window)->GetGeometry().IsFlipped(Qt::Horizontal));
    choose("action_preview_mode_flip_vertically");
    QVERIFY(Preview(window)->GetGeometry().IsFlipped(Qt::Vertical));

    choose("action_global_add_bookmark");
    QCOMPARE(CloseBookmarkBubble(window), QStringLiteral("Bookmark Added"));
    const BookmarkStore& bookmarks = window.GetBookmarks();
    QCOMPARE(bookmarks.GetBar().children.size(), qsizetype(1));
    const BookmarkStore::Item& bookmark = bookmarks.GetBar().children.at(0);
    QCOMPARE(bookmark.location, (VfsPath{first, QString()}));
    QVERIFY(bookmark.page.has_value());
    QCOMPARE(bookmark.page->name, QStringLiteral("002.png"));
    QCOMPARE(bookmark.page->mode, BookmarkStore::Mode::Preview);

    QSignalSpy ready(&window.GetNavigator(), &ContentNavigator::ItemsReady);
    choose("action_preview_mode_next_folder");
    QVERIFY(ready.wait());
    QCOMPARE(window.GetNavigator().GetLocation().host, second);
    QVERIFY(window.IsPreviewMode());
    choose("action_preview_mode_previous_folder");
    QVERIFY(ready.wait());
    QCOMPARE(window.GetNavigator().GetLocation().host, first);
    QVERIFY(window.IsPreviewMode());
    // At the first page of the folder before (M7-03), the reading mode there.
    QTRY_COMPARE(Preview(window)->GetPageIndex(), 0);
    choose("actionToReadingMode");
    QTRY_VERIFY(window.IsReadingMode());
    QTRY_COMPARE(Reading(window)->GetCurrentPage(), 0);
    QCOMPARE(Reading(window)->GetPages().at(0).path.GetParent()->host, first);
}

void TestMainWindow::animation_controls_autoplayLoopPlayAndSpeedInTheToolBar()
{
    // M13-03 (docs/milestones/M13-double-page.md, 圖 8): autoplay and loop,
    // buttons pressed while on, as the View menu's items and the settings;
    // then play; then the speed, chosen from its menu, the View menu's.
    settings_->SetPreviewAnimationLoop(false);
    const QString album = Data(QStringLiteral("動畫"));
    CreateAnimation(album);
    MainWindow window(*settings_, paths_);
    EnterPreviewIn(window, album, 0);
    auto* autoplay = window.findChild<QToolButton*>(QStringLiteral("animationAutoplayButton"));
    auto* loop = window.findChild<QToolButton*>(QStringLiteral("animationLoopButton"));
    auto* speed = window.findChild<QToolButton*>(QStringLiteral("animationSpeedButton"));
    QVERIFY(autoplay != nullptr && loop != nullptr && speed != nullptr);
    QVERIFY(autoplay->isCheckable());
    QVERIFY(loop->isCheckable());
    QVERIFY(autoplay->isChecked());
    QVERIFY(!loop->isChecked());
    QVERIFY(!autoplay->icon().isNull());
    QVERIFY(!loop->icon().isNull());
    QCOMPARE(autoplay->toolTip(), QStringLiteral("Autoplay"));
    QCOMPARE(loop->toolTip(), QStringLiteral("Loop"));
    for (const QToolButton* button : {autoplay, loop, speed}) {
        QCOMPARE(button->focusPolicy(), Qt::NoFocus);  // the keys stay with the page
    }
    loop->click();
    QVERIFY(settings_->GetPreviewAnimationLoop());
    QVERIFY(Action(window, "actionAnimationLoop")->isChecked());
    QVERIFY(loop->isChecked());
    Action(window, "actionAnimationAutoplay")->trigger();  // the menu's
    QVERIFY(!autoplay->isChecked());
    QVERIFY(!settings_->GetPreviewAnimationAutoplay());

    QCOMPARE(speed->text(), QStringLiteral("1\u00D7"));
    QCOMPARE(speed->popupMode(), QToolButton::InstantPopup);
    QCOMPARE(speed->menu()->actions(),
             window.findChild<QMenu*>(QStringLiteral("menuAnimationSpeed"))->actions());
    Action(window, "actionAnimationSpeed5")->trigger();  // 1.5x
    QCOMPARE(speed->text(), QStringLiteral("1.5\u00D7"));
    QCOMPARE(settings_->GetPreviewAnimationSpeed(), 1.5);
    QVERIFY(Toasts(window).contains(QStringLiteral("Playback speed: 1.5\u00D7")));
}

void TestMainWindow::animation_page_showsItsControlsInTheBars()
{
    // docs/milestones/M12-animation.md, 圖 1: on an animation, play or pause
    // left of the viewing buttons, and the frame between the name and the
    // zoom, with the speed when it is not 1x; neither on other pages.
    const QString album = Data(QStringLiteral("動畫"));
    CreateAnimation(album);
    MainWindow window(*settings_, paths_);
    EnterPreviewIn(window, album, 0);
    QVERIFY(Preview(window)->IsAnimated());
    // The modes' buttons at the end since M32.5 (實作時的決定 2, M32.5-01).
    QCOMPARE(
        ShownToolBarItems(window),
        (QStringList{"action_global_go_back", "action_global_go_forward", "action_global_go_up",
                     "action_global_refresh", "locationEdit", "animationAutoplayButton",
                     "animationLoopButton", "animationButton", "animationSpeedButton",
                     "displayModeButton", "actionZoomOut", "actionZoomIn",
                     "action_global_toggle_fullscreen", "action_global_toggle_thumbnail_mode",
                     "action_global_toggle_preview_mode", "action_global_toggle_reading_mode"}));
    auto* button = window.findChild<QToolButton*>(QStringLiteral("animationButton"));
    QCOMPARE(button->defaultAction(), Action(window, "action_preview_mode_toggle_animation"));
    QCOMPARE(button->focusPolicy(), Qt::NoFocus);  // the keys stay with the page
    QCOMPARE(button->toolTip(), QStringLiteral("Pause (P)"));
    const auto* name = window.findChild<QLabel*>(QStringLiteral("pageNameLabel"));
    const auto* frame = window.findChild<QLabel*>(QStringLiteral("animationFrameLabel"));
    const auto* zoom = window.findChild<QLabel*>(QStringLiteral("zoomLabel"));
    QVERIFY(frame->isVisible());
    QVERIFY(name->geometry().right() < frame->geometry().left());
    QVERIFY(frame->geometry().right() < zoom->geometry().left());

    // Paused: the button plays; the frame shown, and the speed once not 1x.
    button->click();
    QCOMPARE(button->toolTip(), QStringLiteral("Play (P)"));
    const int shown = Preview(window)->GetAnimation().GetFrameIndex() + 1;
    QCOMPARE(frame->text(), QStringLiteral("%1 / 5").arg(shown));
    Action(window, "actionAnimationSpeed7")->trigger();  // 2x
    QCOMPARE(frame->text(), QStringLiteral("%1 / 5 (2\u00D7)").arg(shown));
    QTest::keyClick(Preview(window), Qt::Key_Period);
    QTRY_COMPARE(frame->text(), QStringLiteral("%1 / 5 (2\u00D7)").arg(shown % 5 + 1));

    // Another page: neither; the menu's item stays, grey.
    QSignalSpy page_shown(Preview(window), &PreviewPanel::PageShown);
    Action(window, "action_preview_mode_next_image")->trigger();
    QVERIFY(page_shown.wait());
    QCOMPARE(Preview(window)->GetPagePath().GetName(), QStringLiteral("002.png"));
    // (The toolbar hides the button itself once it is laid out again.)
    QVERIFY(!ShownToolBarItems(window).contains(QStringLiteral("animationButton")));
    QVERIFY(!frame->isVisible());
    QVERIFY(Action(window, "action_preview_mode_toggle_animation")->isVisible());
    QVERIFY(!Action(window, "action_preview_mode_toggle_animation")->isEnabled());

    // Back on it, then in the thumbnail mode: neither.
    Action(window, "action_preview_mode_previous_image")->trigger();
    QVERIFY(page_shown.wait());
    QVERIFY(ShownToolBarItems(window).contains(QStringLiteral("animationButton")));
    QVERIFY(frame->isVisible());
    QTest::keyClick(Preview(window), Qt::Key_Escape);
    QVERIFY(!window.IsPreviewMode());
    QVERIFY(!ShownToolBarItems(window).contains(QStringLiteral("animationButton")));
    QVERIFY(!frame->isVisible());
}

void TestMainWindow::fullScreen_toggled_comesBackToTheWindowAsItWas()
{
    // docs/milestones/M7-preview-mode.md, 全螢幕: F11, the toolbar button and
    // the menus are this action; back from full screen, a maximized window
    // is maximized again.
    MainWindow window(*settings_, paths_);
    window.showMaximized();
    QVERIFY(QTest::qWaitForWindowActive(&window));
    QAction* full_screen = Action(window, "action_global_toggle_fullscreen");
    QVERIFY(full_screen->isCheckable());
    QVERIFY(!full_screen->isChecked());
    full_screen->trigger();
    QTRY_VERIFY(window.isFullScreen());
    QVERIFY(full_screen->isChecked());
    full_screen->trigger();
    QTRY_VERIFY(!window.isFullScreen());
    QVERIFY(window.isMaximized());
    QVERIFY(!full_screen->isChecked());
    // The key.
    List(window)->setFocus();
    QTest::keyClick(List(window), Qt::Key_F11);
    QTRY_VERIFY(window.isFullScreen());
    QTest::keyClick(List(window), Qt::Key_F11);
    QTRY_VERIFY(!window.isFullScreen());
    QVERIFY(window.isMaximized());
}

void TestMainWindow::fullScreen_escapeInThePreviewMode_leavesFullScreenFirst()
{
    MainWindow window(*settings_, paths_);
    EnterPreviewAt(window, 2);
    Action(window, "action_global_toggle_fullscreen")->trigger();
    QTRY_VERIFY(window.isFullScreen());
    QTest::keyClick(Preview(window), Qt::Key_Escape);
    QTRY_VERIFY(!window.isFullScreen());
    QVERIFY(window.IsPreviewMode());
    QTest::keyClick(Preview(window), Qt::Key_Escape);  // then back to the thumbnails
    QVERIFY(!window.IsPreviewMode());
}

void TestMainWindow::fullScreen_altEnter_togglesItAsF11()
{
    // M26 (表 1): Alt+Enter beside F11.
    MainWindow window(*settings_, paths_);
    window.showMaximized();
    QVERIFY(QTest::qWaitForWindowActive(&window));
    List(window)->setFocus();
    QTest::keyClick(List(window), Qt::Key_Return, Qt::AltModifier);
    QTRY_VERIFY(window.isFullScreen());
    QTest::keyClick(List(window), Qt::Key_Return, Qt::AltModifier);
    QTRY_VERIFY(!window.isFullScreen());
    QVERIFY(window.isMaximized());
}

void TestMainWindow::fullScreen_altEnterOfKeypad_togglesItAsTheMainOne()
{
    // M26-01 (the owner): Alt+Return is both Enter keys.
    MainWindow window(*settings_, paths_);
    window.showMaximized();
    QVERIFY(QTest::qWaitForWindowActive(&window));
    List(window)->setFocus();
    QTest::keyClick(List(window), Qt::Key_Enter, Qt::AltModifier | Qt::KeypadModifier);
    QTRY_VERIFY(window.isFullScreen());
    QTest::keyClick(List(window), Qt::Key_Enter, Qt::AltModifier | Qt::KeypadModifier);
    QTRY_VERIFY(!window.isFullScreen());
    QVERIFY(window.isMaximized());
}

void TestMainWindow::fullScreen_escapeTakenOffLeaving_onlyLeavesFullScreen()
{
    // M26: Esc taken off leaving the preview mode does not go back to the
    // thumbnails; in full screen, the window's own Esc still leaves it, as
    // in the thumbnail mode (docs/milestones/M26-shortcuts-and-mouse.md,
    // 實作時的決定).
    MainWindow window(*settings_, paths_);
    EnterPreviewAt(window, 2);
    QVERIFY(window.GetShortcuts().SetShortcuts(KeyContext::PreviewMode, KeyAction::LeaveMode, {}));
    QTest::keyClick(Preview(window), Qt::Key_Escape);
    QVERIFY(window.IsPreviewMode());
    Action(window, "action_global_toggle_fullscreen")->trigger();
    QTRY_VERIFY(window.isFullScreen());
    QTest::keyClick(Preview(window), Qt::Key_Escape);
    QTRY_VERIFY(!window.isFullScreen());
    QVERIFY(window.IsPreviewMode());
}

void TestMainWindow::fullScreen_mouseStill_pointerHidesAfterAWhile()
{
    // M16 (4.2-6): in full screen, the preview mode hides the mouse pointer
    // once it has stood still 2 seconds over the page; moving it shows it,
    // and so does leaving full screen.
    const auto hidden = [] {
        return QGuiApplication::overrideCursor() != nullptr &&
               QGuiApplication::overrideCursor()->shape() == Qt::BlankCursor;
    };
    MainWindow window(*settings_, paths_);
    EnterPreviewAt(window, 2);
    window.activateWindow();
    QVERIFY(QTest::qWaitForWindowActive(&window));
    Action(window, "action_global_toggle_fullscreen")->trigger();
    QTRY_VERIFY(window.isFullScreen());
    QWidget* view = Preview(window)->viewport();
    QTest::mouseMove(view, view->rect().center());
    QTRY_VERIFY_WITH_TIMEOUT(hidden(), 5000);
    QTest::mouseMove(view, view->rect().center() + QPoint(20, 20));
    QVERIFY(!hidden());
    QTRY_VERIFY_WITH_TIMEOUT(hidden(), 5000);
    Action(window, "action_global_toggle_fullscreen")->trigger();
    QTRY_VERIFY(!window.isFullScreen());
    QVERIFY(!hidden());
}

void TestMainWindow::hideCursorIfIdle_whereThePointerIsUsed_itStays()
{
    // When the pointer has stood still: hidden in full screen over the page
    // (the preview or the reading mode), but not in a window, with a menu
    // open, the bars shown over the page (the pointer is on them), or in the
    // thumbnail mode. The bars auto-hidden, as full screen had them in 1.3.0
    // (by the layout since M28; shown:
    // hideCursorIfIdle_fullScreenWithTheBarsShown_onlyOverThePage()).
    settings_->SetBarMode(LayoutBar::Top, BarMode::AutoHide);
    settings_->SetBarMode(LayoutBar::Bottom, BarMode::AutoHide);
    const auto hidden = [] {
        return QGuiApplication::overrideCursor() != nullptr &&
               QGuiApplication::overrideCursor()->shape() == Qt::BlankCursor;
    };
    const auto wake = [](QWidget* view) {
        QTest::mouseMove(view, view->rect().center());
        QTest::mouseMove(view, view->rect().center() + QPoint(10, 10));
    };
    MainWindow window(*settings_, paths_);
    EnterPreviewAt(window, 2);
    window.activateWindow();
    QVERIFY(QTest::qWaitForWindowActive(&window));
    QWidget* view = Preview(window)->viewport();
    window.HideCursorIfIdle();
    QVERIFY(!hidden());  // in a window
    Action(window, "action_global_toggle_fullscreen")->trigger();
    QTRY_VERIFY(window.isFullScreen());
    window.HideCursorIfIdle();
    QVERIFY(hidden());
    wake(view);
    QVERIFY(!hidden());

    QMenu menu;
    menu.addAction(QStringLiteral("An item"));
    menu.popup(window.mapToGlobal(QPoint(10, 10)));
    QTRY_VERIFY(QApplication::activePopupWidget() == &menu);
    window.HideCursorIfIdle();
    QVERIFY(!hidden());
    menu.close();
    QTRY_VERIFY(QApplication::activePopupWidget() == nullptr);

    QTest::keyClick(Preview(window), Qt::Key_Tab);  // the bars over the page
    QVERIFY(IsTopBarShown(window));
    window.HideCursorIfIdle();
    QVERIFY(!hidden());
    QTest::keyClick(Preview(window), Qt::Key_Tab);

    Action(window, "action_global_toggle_reading_mode")->trigger();
    QTRY_VERIFY(window.IsReadingMode());
    window.HideCursorIfIdle();
    QVERIFY(hidden());
    Action(window, "action_global_toggle_thumbnail_mode")->trigger();
    QTRY_VERIFY(!window.IsPreviewMode() && !window.IsReadingMode());
    QVERIFY(!hidden());  // shown again on leaving
    window.HideCursorIfIdle();
    QVERIFY(!hidden());
}

void TestMainWindow::hideCursorIfIdle_fullScreenWithTheBarsShown_onlyOverThePage()
{
    // The bars shown in full screen by the layout (docs/milestones/
    // M28-layout.md, 設計重點 3.2): over the page the pointer hides, on them
    // it stays, as on floating ones (M16).
    const auto hidden = [] {
        return QGuiApplication::overrideCursor() != nullptr &&
               QGuiApplication::overrideCursor()->shape() == Qt::BlankCursor;
    };
    MainWindow window(*settings_, paths_);
    EnterPreviewAt(window, 2);
    window.activateWindow();
    QVERIFY(QTest::qWaitForWindowActive(&window));
    Action(window, "action_global_toggle_fullscreen")->trigger();
    QTRY_VERIFY(window.isFullScreen());
    QVERIFY(IsTopBarShown(window));
    QVERIFY(IsBottomBarShown(window));
    QToolBar* toolbar = ToolBar(window);
    MoveMouseTo(toolbar, toolbar->rect().center());
    window.HideCursorIfIdle();
    QVERIFY(!hidden());
    MoveMouseTo(window.statusBar(), window.statusBar()->rect().center());
    window.HideCursorIfIdle();
    QVERIFY(!hidden());
    QWidget* view = Preview(window)->viewport();
    MoveMouseTo(view, view->rect().center());
    window.HideCursorIfIdle();
    QVERIFY(hidden());
    QTest::mouseMove(view, view->rect().center() + QPoint(10, 10));  // used again
    QVERIFY(!hidden());
    // Auto-hidden, shown by Tab and hidden again with the pointer still on
    // where the toolbar was: the page's, as they are hidden (code review).
    settings_->SetBarMode(LayoutBar::Top, BarMode::AutoHide);
    settings_->SetBarMode(LayoutBar::Bottom, BarMode::AutoHide);
    window.ApplySettings();
    QVERIFY(!toolbar->isVisible());
    QTest::keyClick(Preview(window), Qt::Key_Tab);
    QVERIFY(toolbar->isVisible());
    MoveMouseTo(toolbar, toolbar->rect().center());
    QTest::keyClick(Preview(window), Qt::Key_Tab);
    QVERIFY(!toolbar->isVisible());
    window.HideCursorIfIdle();
    QVERIFY(hidden());
}

void TestMainWindow::readingMode_doubleClick_togglesFullScreen()
{
    // M16 (4.2-6): as in the preview mode with clicks not turning pages
    // (the reading mode has none).
    MainWindow window(*settings_, paths_);
    EnterPreviewAt(window, 2);
    Action(window, "action_global_toggle_reading_mode")->trigger();
    QTRY_VERIFY(window.IsReadingMode());
    QWidget* view = Reading(window)->viewport();
    // Let go after each (the double click ends pressed): no button held
    // for the tests after.
    QTest::mouseDClick(view, Qt::LeftButton, {}, view->rect().center());
    QTest::mouseRelease(view, Qt::LeftButton, {}, view->rect().center());
    QTRY_VERIFY(window.isFullScreen());
    QTest::mouseDClick(view, Qt::LeftButton, {}, view->rect().center());
    QTest::mouseRelease(view, Qt::LeftButton, {}, view->rect().center());
    QTRY_VERIFY(!window.isFullScreen());
}

void TestMainWindow::globalShortcuts_eachModeAndTheLocationField_reachTheirActions()
{
    // 4.2-3 (M16): each global action, by its key, in each of the three
    // modes with the focus on the view: triggered whenever it is enabled.
    // In the location field each key is either the field's (editing the
    // text, or a file operation's: M6-05, M14-10) or still its action's;
    // never neither, nor both. The actions are cut from what they do, so
    // that nothing opens, moves or quits.
    QStringList missed;
    const auto check = [&missed](MainWindow& window, const QString& where, QWidget* focus) {
        window.activateWindow();
        QVERIFY(QTest::qWaitForWindowActive(&window));
        int checked = 0;
        for (QAction* action : window.findChildren<QAction*>()) {
            if (!action->objectName().startsWith(QLatin1String("action_global_")) ||
                action->shortcut().isEmpty() || !action->isEnabled()) {
                continue;
            }
            QObject::disconnect(action, &QAction::triggered, nullptr, nullptr);
            QObject::disconnect(action, &QAction::toggled, nullptr, nullptr);
            bool taken = false;
            if (qobject_cast<QLineEdit*>(focus) != nullptr) {
                QKeyEvent override(QEvent::ShortcutOverride, action->shortcut()[0].key(),
                                   action->shortcut()[0].keyboardModifiers());
                override.ignore();
                QApplication::sendEvent(focus, &override);
                taken = override.isAccepted();
            }
            QSignalSpy triggered(action, &QAction::triggered);
            focus->setFocus();
            QTest::keySequence(focus, action->shortcut());
            if (triggered.count() != (taken ? 0 : 1)) {
                missed << QStringLiteral("%1: %2 (%3, %4)")
                              .arg(where, action->objectName(), action->shortcut().toString())
                              .arg(triggered.count());
            }
            ++checked;
        }
        QVERIFY2(checked >= 10, qPrintable(where));
    };
    {
        MainWindow window(*settings_, paths_);
        NavigateAndWait(window, Data(QStringLiteral("作品A")));
        ShowWithFocusInList(window);
        check(window, QStringLiteral("thumbnails"), List(window));
    }
    {
        MainWindow window(*settings_, paths_);
        EnterPreviewAt(window, 2);
        check(window, QStringLiteral("preview"), Preview(window));
    }
    {
        MainWindow window(*settings_, paths_);
        EnterPreviewAt(window, 2);
        Action(window, "action_global_toggle_reading_mode")->trigger();
        QTRY_VERIFY(window.IsReadingMode());
        check(window, QStringLiteral("reading"), Reading(window));
    }
    {
        MainWindow window(*settings_, paths_);
        NavigateAndWait(window, Data(QStringLiteral("作品A")));
        ShowWithFocusInList(window);
        check(window, QStringLiteral("location"),
              window.findChild<QLineEdit*>(QStringLiteral("locationEdit")));
    }
    QVERIFY2(missed.isEmpty(), qPrintable(missed.join(u'\n')));
}

void TestMainWindow::modeSwitch_betweenPreviewAndReading_noEmptyFrameBetween()
{
    // M16 (4.2-1): between the preview and the reading modes the page is
    // scaled again for the other one; until then the new mode's view was
    // empty, a flash of the background between two pages. The view as it
    // was stays over it until the page is shown.
    const QString album = Data(QStringLiteral("大圖"));
    CreateLargeUprightImages(album);
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    EnterPreviewIn(window, album, 0);
    QTRY_VERIFY_WITH_TIMEOUT(Preview(window)->GetPage().image.has_value(), 10000);
    QWidget* views = Preview(window)->parentWidget();
    const auto frame = [](QWidget* widget) {
        return widget->grab().toImage().convertToFormat(QImage::Format_RGB32);
    };
    // The page (red) in the middle of the views.
    const auto page_in = [](const QImage& image) {
        int red = 0;
        for (int y = image.height() / 3; y < image.height() * 2 / 3; y += 4) {
            for (int x = image.width() / 3; x < image.width() * 2 / 3; x += 4) {
                const QColor colour = image.pixelColor(x, y);
                red += colour.red() > 180 && colour.green() < 100 && colour.blue() < 100 ? 1 : 0;
            }
        }
        return red > 50;
    };

    // The next frame: as the views are drawn right after the switch, before
    // the page can arrive.
    QImage before = frame(views);
    QVERIFY(page_in(before));
    Action(window, "action_global_toggle_reading_mode")->trigger();
    QVERIFY(Reading(window)->IsLoading());  // scaled again
    QCOMPARE(frame(views), before);
    // Then the reading mode's own view, with the page.
    QTRY_VERIFY_WITH_TIMEOUT(frame(views) == frame(Reading(window)), 10000);
    QVERIFY(page_in(frame(views)));

    before = frame(views);
    Action(window, "action_global_toggle_preview_mode")->trigger();
    QVERIFY(Preview(window)->IsLoading());
    QCOMPARE(frame(views), before);
    QTRY_VERIFY_WITH_TIMEOUT(frame(views) == frame(Preview(window)), 10000);
    QVERIFY(page_in(frame(views)));
}

void TestMainWindow::modeSwitch_toTheThumbnailsBeforeThePageIsShown_thumbnailsAtOnce()
{
    // The view kept over the reading mode until its page is shown (M16) is
    // not kept over the thumbnails gone to before that.
    const QString album = Data(QStringLiteral("大圖"));
    CreateLargeUprightImages(album);
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    EnterPreviewIn(window, album, 0);
    QTRY_VERIFY_WITH_TIMEOUT(Preview(window)->GetPage().image.has_value(), 10000);
    auto* frozen = window.findChild<FrozenView*>();
    QVERIFY(frozen != nullptr);
    QVERIFY(!frozen->IsFrozen());
    Action(window, "action_global_toggle_reading_mode")->trigger();
    QVERIFY(Reading(window)->IsLoading());
    QVERIFY(frozen->IsFrozen());
    QCoreApplication::processEvents();
    Action(window, "action_global_toggle_thumbnail_mode")->trigger();
    QVERIFY(!window.IsPreviewMode() && !window.IsReadingMode());
    QVERIFY(!frozen->IsFrozen());
}

void TestMainWindow::modeSwitch_imageOpenedFromTheReadingMode_thawedOnceItsPageIsShown()
{
    // An image opened in the reading mode is shown in the preview mode while
    // its folder is listed: the reading mode's view stayed over its page,
    // shown, to the end of the 500 ms (M16 code review). Its page in the
    // cache, shown before; many files, listed a while.
    const QString first = Data(QStringLiteral("第一"));
    CreateUprightImages(first, {QStringLiteral("001.png"), QStringLiteral("002.png")});
    const QString many = Data(QStringLiteral("很多"));
    QStringList names;
    for (int i = 0; i < 300; ++i) {
        names << QStringLiteral("%1.png").arg(i, 4, 10, QLatin1Char('0'));
    }
    CreateUprightImages(many, names);
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    const auto shown = [&window](const QString& name) {
        return !Preview(window)->IsLoading() && Preview(window)->GetPage().image.has_value() &&
               Preview(window)->GetPage().path.GetName() == name;
    };
    EnterPreviewIn(window, many, 0);
    QTRY_VERIFY_WITH_TIMEOUT(shown(QStringLiteral("0000.png")), 10000);
    window.OpenPaths({first + QStringLiteral("/001.png")});
    QTRY_VERIFY_WITH_TIMEOUT(shown(QStringLiteral("001.png")) && !window.GetNavigator().IsListing(),
                             10000);
    auto* frozen = window.findChild<FrozenView*>();
    Action(window, "action_global_toggle_reading_mode")->trigger();
    QTRY_VERIFY_WITH_TIMEOUT(!Reading(window)->IsLoading() && !frozen->IsFrozen(), 10000);
    window.OpenPaths({many + QStringLiteral("/0000.png")});
    QVERIFY(window.IsPreviewMode());
    QVERIFY(window.GetNavigator().IsListing());
    QTRY_VERIFY_WITH_TIMEOUT(shown(QStringLiteral("0000.png")), 10000);
    QVERIFY(!frozen->IsFrozen());
}

void TestMainWindow::hideCursorIfIdle_pointerOverAnotherWindowOfTheProgram_staysAndComesBack()
{
    // M16 code review: in full screen, the pointer resting on a window of
    // the program in front of the page (the image information) was hidden,
    // and moving it there did not show it; nor over a menu opened with the
    // keys while it was hidden.
    const auto hidden = [] {
        return QGuiApplication::overrideCursor() != nullptr &&
               QGuiApplication::overrideCursor()->shape() == Qt::BlankCursor;
    };
    // A move over a window in front of the full screen one, to it: the
    // offscreen platform gives a move at a place to the first window there.
    // Spontaneous, as the system's: not QApplication::sendEvent(), which
    // makes it not (M26-R1; as Esc in another window).
    const auto move_over = [](QWidget* widget, const QPoint& pos) {
        QMouseEvent move(QEvent::MouseMove, pos, widget->mapToGlobal(pos), Qt::NoButton,
                         Qt::NoButton, Qt::NoModifier);
        QSpontaneKeyEvent::setSpontaneous(&move);
        QCoreApplication::instance()->notify(widget, &move);
    };
    MainWindow window(*settings_, paths_);
    EnterPreviewAt(window, 2);
    window.activateWindow();
    QVERIFY(QTest::qWaitForWindowActive(&window));
    Action(window, "action_global_toggle_fullscreen")->trigger();
    QTRY_VERIFY(window.isFullScreen());
    QWidget* view = Preview(window)->viewport();
    QWidget other;  // in front, as the image information
    other.resize(200, 100);
    other.show();
    QVERIFY(QTest::qWaitForWindowExposed(&other));
    window.activateWindow();  // the page clicked
    QVERIFY(QTest::qWaitForWindowActive(&window));
    move_over(&other, QPoint(50, 50));
    window.HideCursorIfIdle();
    QVERIFY(!hidden());
    QTest::mouseMove(view, view->rect().center());
    window.HideCursorIfIdle();
    QVERIFY(hidden());
    move_over(&other, QPoint(60, 60));
    QVERIFY(!hidden());

    QTest::mouseMove(view, view->rect().center() + QPoint(5, 5));
    window.HideCursorIfIdle();
    QVERIFY(hidden());
    QMenu menu;
    menu.addAction(QStringLiteral("An item"));
    menu.popup(window.mapToGlobal(QPoint(10, 10)));  // with the keys: the pointer still
    QTRY_VERIFY(QApplication::activePopupWidget() == &menu);
    QVERIFY(hidden());
    move_over(&menu, QPoint(20, 10));
    QVERIFY(!hidden());
    menu.close();
}

void TestMainWindow::hideCursorIfIdle_pointerInUse_triesAgainAfterAWhile()
{
    // The pointer not hidden while in use (here a menu open): after a while
    // it is tried again (M16 code review: it was not, and the pointer stayed
    // over the page once the menu was closed with the keys).
    const auto hidden = [] {
        return QGuiApplication::overrideCursor() != nullptr &&
               QGuiApplication::overrideCursor()->shape() == Qt::BlankCursor;
    };
    MainWindow window(*settings_, paths_);
    EnterPreviewAt(window, 2);
    window.activateWindow();
    QVERIFY(QTest::qWaitForWindowActive(&window));
    Action(window, "action_global_toggle_fullscreen")->trigger();
    QTRY_VERIFY(window.isFullScreen());
    QMenu menu;  // in use, while a menu is open
    menu.addAction(QStringLiteral("An item"));
    menu.popup(window.mapToGlobal(QPoint(10, 10)));
    QTRY_VERIFY(QApplication::activePopupWidget() == &menu);
    QSignalSpy tried(&window.GetCursorTimer(), &QTimer::timeout);
    QTRY_VERIFY_WITH_TIMEOUT(tried.count() > 0, 5000);
    QVERIFY(!hidden());
    QVERIFY(window.GetCursorTimer().isActive());  // again after a while
    menu.close();
    QTRY_VERIFY(QApplication::activePopupWidget() == nullptr);
    // The window active again, as the system has it once a menu closes.
    // Offscreen on macOS it is not: Qt takes the menu for the active window
    // there (QApplicationPrivate::notifyActiveWindowChange()), and the
    // offscreen platform gives the focus back to no window (M19, CI).
    window.activateWindow();
    QVERIFY(QTest::qWaitForWindowActive(&window));
    QTRY_VERIFY_WITH_TIMEOUT(hidden(), 5000);
}

void TestMainWindow::fullScreen_switchingBetweenThePageModes_hiddenPointerStaysHidden()
{
    // The mouse has not moved (M16 code review: switching brought the
    // pointer back over the page); back to the thumbnails, it shows.
    const auto hidden = [] {
        return QGuiApplication::overrideCursor() != nullptr &&
               QGuiApplication::overrideCursor()->shape() == Qt::BlankCursor;
    };
    MainWindow window(*settings_, paths_);
    EnterPreviewAt(window, 2);
    window.activateWindow();
    QVERIFY(QTest::qWaitForWindowActive(&window));
    Action(window, "action_global_toggle_fullscreen")->trigger();
    QTRY_VERIFY(window.isFullScreen());
    window.HideCursorIfIdle();
    QVERIFY(hidden());
    Action(window, "action_global_toggle_reading_mode")->trigger();
    QVERIFY(window.IsReadingMode());
    QVERIFY(hidden());
    Action(window, "action_global_toggle_preview_mode")->trigger();
    QVERIFY(window.IsPreviewMode());
    QVERIFY(hidden());
    Action(window, "action_global_toggle_thumbnail_mode")->trigger();
    QVERIFY(!hidden());
}

void TestMainWindow::fullScreen_escapeInTheThumbnailMode_leavesIt()
{
    // The thumbnail mode can be full screen too, with its bars.
    MainWindow window(*settings_, paths_);
    NavigateAndWait(window, Data(QStringLiteral("作品A")));
    ShowWithFocusInList(window);
    Action(window, "action_global_toggle_fullscreen")->trigger();
    QTRY_VERIFY(window.isFullScreen());
    QVERIFY(window.menuBar()->isVisible());
    QVERIFY(window.statusBar()->isVisible());
    QTest::keyClick(List(window), Qt::Key_Escape);
    QTRY_VERIFY(!window.isFullScreen());
}

void TestMainWindow::fullScreen_doubleClickWithoutClickToTurn_togglesIt()
{
    // docs/milestones/M7-preview-mode.md, 滑鼠: when a click does not turn
    // the page.
    MainWindow window(*settings_, paths_);
    EnterPreviewAt(window, 2);
    Preview(window)->SetClickLayout(ClickLayout::None);
    QWidget* page = Preview(window)->viewport();
    const QPoint middle = page->rect().center();
    QTest::mouseDClick(page, Qt::LeftButton, Qt::NoModifier, middle);
    QTest::mouseRelease(page, Qt::LeftButton, Qt::NoModifier, middle);
    QTRY_VERIFY(window.isFullScreen());
    QTest::mouseDClick(page, Qt::LeftButton, Qt::NoModifier, middle);
    QTest::mouseRelease(page, Qt::LeftButton, Qt::NoModifier, middle);
    QTRY_VERIFY(!window.isFullScreen());
}

void TestMainWindow::fullScreen_closed_savesTheWindowAsItWasBefore()
{
    // The next start is not full screen.
    {
        MainWindow window(*settings_, paths_);
        window.resize(640, 480);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        Action(window, "action_global_toggle_fullscreen")->trigger();
        QTRY_VERIFY(window.isFullScreen());
        window.close();
    }
    MainWindow window(*settings_, paths_);
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    QVERIFY(!window.isFullScreen());
    QCOMPARE(window.size(), QSize(640, 480));
}

void TestMainWindow::fullScreen_enteredByTheSystem_closedSavesTheWindowAsItWasBefore()
{
    // Not with the window's action: the system's (the green button on macOS,
    // a window manager's key). The next start is not full screen either.
    {
        MainWindow window(*settings_, paths_);
        window.resize(640, 480);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        window.setWindowState(window.windowState() | Qt::WindowFullScreen);
        QTRY_VERIFY(window.isFullScreen());
        window.close();
    }
    {
        MainWindow window(*settings_, paths_);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        QVERIFY(!window.isFullScreen());
        QCOMPARE(window.size(), QSize(640, 480));
        // Maximized before: maximized again.
        window.showMaximized();
        QTRY_VERIFY(window.isMaximized());
        window.setWindowState(window.windowState() | Qt::WindowFullScreen);
        QTRY_VERIFY(window.isFullScreen());
        window.close();
    }
    MainWindow window(*settings_, paths_);
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    QVERIFY(!window.isFullScreen());
    QVERIFY(window.isMaximized());
}

void TestMainWindow::controlBars_autoHidden_leaveTheWindowToThePage()
{
    // docs/milestones/M7-preview-mode.md, 控制列的隱藏 and 圖 2.
    settings_->SetBarMode(LayoutBar::Top, BarMode::AutoHide);
    settings_->SetBarMode(LayoutBar::Bottom, BarMode::AutoHide);
    const QString album = Data(QStringLiteral("畫冊"));
    CreateImages(album, {QStringLiteral("001.png"), QStringLiteral("002.png")});
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    NavigateAndWait(window, album);
    ShowWithFocusInList(window);
    QVERIFY(IsTopBarShown(window));  // browsing's, always shown (the default)
    QVERIFY(window.statusBar()->isVisible());

    EnterPreviewIn(window, album, 0);
    QVERIFY(!ToolBar(window)->isVisible());
    QVERIFY(window.menuBar()->isNativeMenuBar() || !window.menuBar()->isVisible());
    QVERIFY(!window.findChild<QWidget*>(QStringLiteral("pageSliderBar"))->isVisible());
    QVERIFY(!window.statusBar()->isVisible());
    window.layout()->activate();
    QCOMPARE(Preview(window)->mapTo(&window, QPoint(0, 0)), QPoint(0, 0));
    QCOMPARE(Preview(window)->size(), window.size());

    // One side only, applied at once: the other takes its room.
    settings_->SetBarMode(LayoutBar::Top, BarMode::Shown);
    window.ApplySettings();
    QVERIFY(IsTopBarShown(window));
    QVERIFY(!window.statusBar()->isVisible());
    QTest::keyClick(Preview(window), Qt::Key_Escape);
    QVERIFY(window.statusBar()->isVisible());
}

void TestMainWindow::controlBars_mouseAtTheirPlace_floatOverThePageWithoutMovingIt()
{
    // 圖 3: shown over the page, which keeps its size and place.
    settings_->SetBarMode(LayoutBar::Top, BarMode::AutoHide);
    settings_->SetBarMode(LayoutBar::Bottom, BarMode::AutoHide);
    const QString album = Data(QStringLiteral("大圖"));
    QVERIFY(QDir().mkpath(album));
    CreateStripedImage(album + QStringLiteral("/001.png"));
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    EnterPreviewIn(window, album, 0);
    const double scale = Preview(window)->GetGeometry().GetScale();
    // A column through the middle of the page, away from the bars.
    const auto column = [&window] {
        const QImage grab = window.grab().toImage();
        QList<QRgb> colours;
        for (int y = 150; y < 450; y += 5) {
            colours << grab.pixel((QPointF(400, y) * grab.devicePixelRatio()).toPoint());
        }
        return colours;
    };
    const QList<QRgb> before = column();
    QWidget* page = Preview(window)->viewport();

    // Where the top bars were: shown after a moment.
    QTest::mouseMove(page, QPoint(400, 2));
    QTRY_VERIFY(IsTopBarShown(window));
    QVERIFY(!IsBottomBarShown(window));
    QCOMPARE(Preview(window)->GetGeometry().GetScale(), scale);
    QCOMPARE(column(), before);
    // Away from them: hidden after a while.
    QTest::mouseMove(page, QPoint(400, 300));
    QTRY_VERIFY(!ToolBar(window)->isVisible());
    QCOMPARE(Preview(window)->GetGeometry().GetScale(), scale);
    QCOMPARE(column(), before);

    // The bottom ones likewise.
    QTest::mouseMove(page, QPoint(400, page->height() - 2));
    QTRY_VERIFY(IsBottomBarShown(window));
    QVERIFY(!ToolBar(window)->isVisible());
    QCOMPARE(column(), before);
    QTest::mouseMove(page, QPoint(400, 300));
    QTRY_VERIFY(!window.statusBar()->isVisible());
    QCOMPARE(column(), before);
}

void TestMainWindow::controlBars_tab_showsAndHidesThem()
{
    settings_->SetBarMode(LayoutBar::Top, BarMode::AutoHide);
    settings_->SetBarMode(LayoutBar::Bottom, BarMode::AutoHide);
    const QString album = Data(QStringLiteral("畫冊"));
    CreateImages(album, {QStringLiteral("001.png"), QStringLiteral("002.png")});
    MainWindow window(*settings_, paths_);
    EnterPreviewIn(window, album, 0);
    QTest::keyClick(Preview(window), Qt::Key_Tab);
    QVERIFY(IsTopBarShown(window));
    QVERIFY(IsBottomBarShown(window));
    QTest::keyClick(Preview(window), Qt::Key_Tab);
    QVERIFY(!ToolBar(window)->isVisible());
    QVERIFY(!IsBottomBarShown(window));
    QVERIFY(QApplication::focusWidget() == Preview(window));  // the keys stay with the page
}

void TestMainWindow::controlBars_tab_shownByTheLayout_staysAsItIs()
{
    // docs/milestones/M28-layout.md, 設計重點 5.1 (M28-04): Tab shows and
    // hides the auto-hidden ones only, as in 1.3.0; those always shown stay,
    // the page where it is, in full screen too.
    const QString album = Data(QStringLiteral("畫冊"));
    CreateImages(album, {QStringLiteral("001.png"), QStringLiteral("002.png")});
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    EnterPreviewIn(window, album, 0);
    window.layout()->activate();
    const QRect page = Preview(window)->geometry();
    QTest::keyClick(Preview(window), Qt::Key_Tab);
    QVERIFY(IsTopBarShown(window));
    QVERIFY(IsBottomBarShown(window));
    window.layout()->activate();
    QCOMPARE(Preview(window)->geometry(), page);
    QVERIFY(QApplication::focusWidget() == Preview(window));  // the keys stay with the page
    QTest::keyClick(Preview(window), Qt::Key_Tab);
    QVERIFY(IsTopBarShown(window));
    QVERIFY(IsBottomBarShown(window));

    Action(window, "action_global_toggle_fullscreen")->trigger();
    QTRY_VERIFY(window.isFullScreen());
    QTest::keyClick(Preview(window), Qt::Key_Tab);
    QVERIFY(IsTopBarShown(window));
    QVERIFY(IsBottomBarShown(window));
}

void TestMainWindow::controlBars_tab_oneShownOneAutoHidden_onlyTheAutoHiddenOne()
{
    // 設計重點 5.1 (M28-04): the auto-hidden one shown over the page and
    // hidden again, the page not scaled again; the other as the layout has it.
    settings_->SetBarMode(LayoutBar::Bottom, BarMode::AutoHide);
    const QString album = Data(QStringLiteral("大圖"));
    QVERIFY(QDir().mkpath(album));
    CreateStripedImage(album + QStringLiteral("/001.png"));
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    EnterPreviewIn(window, album, 0);
    window.layout()->activate();
    const double scale = Preview(window)->GetGeometry().GetScale();
    QVERIFY(IsTopBarShown(window));
    QVERIFY(!window.statusBar()->isVisible());
    QTest::keyClick(Preview(window), Qt::Key_Tab);
    QVERIFY(IsTopBarShown(window));
    QVERIFY(IsBottomBarShown(window));
    window.layout()->activate();
    QCOMPARE(Preview(window)->GetGeometry().GetScale(), scale);  // over the page
    QTest::keyClick(Preview(window), Qt::Key_Tab);
    QVERIFY(IsTopBarShown(window));
    QVERIFY(!window.statusBar()->isVisible());
    window.layout()->activate();
    QCOMPARE(Preview(window)->GetGeometry().GetScale(), scale);

    // As when auto-hidden: away with the mouse, once it was over the bar
    // (R2-U107, M31.5: until then it stays).
    QTest::keyClick(Preview(window), Qt::Key_Tab);
    QVERIFY(IsBottomBarShown(window));
    QWidget* view = Preview(window)->viewport();
    MoveMouseTo(view, QPoint(400, 300));
    QVERIFY(IsBottomBarShown(window));
    MoveMouseTo(&window, QPoint(400, window.height() - 2));  // on the status bar
    MoveMouseTo(view, QPoint(400, 300));
    QTRY_VERIFY(!window.statusBar()->isVisible());
    QVERIFY(IsTopBarShown(window));
}

void TestMainWindow::controlBars_tab_hiddenAgain_otherModeWindowStateOrSettings()
{
    // Shown by Tab, hidden again in another mode, when the window is
    // maximized or restored, in or out of full screen, and when the settings
    // are applied, as in 1.3.0 (docs/milestones/M28-layout.md, 設計重點 5.1).
    settings_->SetBarMode(LayoutBar::Top, BarMode::AutoHide);
    settings_->SetBarMode(LayoutBar::Bottom, BarMode::AutoHide);
    const QString album = Data(QStringLiteral("畫冊"));
    CreateImages(album, {QStringLiteral("001.png"), QStringLiteral("002.png")});
    MainWindow window(*settings_, paths_);
    EnterPreviewIn(window, album, 0);
    QTest::keyClick(Preview(window), Qt::Key_Tab);
    QVERIFY(IsTopBarShown(window));
    QTest::keyClick(Preview(window), Qt::Key_3);  // the reading mode
    QTRY_VERIFY(window.IsReadingMode());
    QVERIFY(!ToolBar(window)->isVisible());
    QVERIFY(!IsBottomBarShown(window));

    QTest::keyClick(Reading(window), Qt::Key_Tab);
    QVERIFY(IsTopBarShown(window));
    window.setWindowState(Qt::WindowMaximized);
    QVERIFY(!ToolBar(window)->isVisible());
    QVERIFY(!IsBottomBarShown(window));
    QTest::keyClick(Reading(window), Qt::Key_Tab);
    QVERIFY(IsTopBarShown(window));
    window.setWindowState(Qt::WindowNoState);
    QVERIFY(!ToolBar(window)->isVisible());
    QVERIFY(!IsBottomBarShown(window));

    QTest::keyClick(Reading(window), Qt::Key_Tab);
    QVERIFY(IsTopBarShown(window));
    Action(window, "action_global_toggle_fullscreen")->trigger();
    QTRY_VERIFY(window.isFullScreen());
    QVERIFY(!ToolBar(window)->isVisible());
    QVERIFY(!IsBottomBarShown(window));
    QTest::keyClick(Reading(window), Qt::Key_Tab);
    QVERIFY(IsTopBarShown(window));
    Action(window, "action_global_toggle_fullscreen")->trigger();
    QTRY_VERIFY(!window.isFullScreen());
    QVERIFY(!ToolBar(window)->isVisible());
    QVERIFY(!IsBottomBarShown(window));

    QTest::keyClick(Reading(window), Qt::Key_Tab);
    QVERIFY(IsTopBarShown(window));
    window.ApplySettings();
    QVERIFY(!ToolBar(window)->isVisible());
    QVERIFY(!IsBottomBarShown(window));
}

void TestMainWindow::controlBars_fullScreen_followTheLayout()
{
    // docs/milestones/M28-layout.md, 設計重點 3.2 (the owner, 2026-12-17): as
    // the layout has them before, not hidden besides (1.3.0 hid the page
    // modes' whatever the settings); the thumbnail mode's shown always, as in
    // 1.3.0 (M28-01).
    const QString album = Data(QStringLiteral("畫冊"));
    CreateImages(album, {QStringLiteral("001.png"), QStringLiteral("002.png")});
    MainWindow window(*settings_, paths_);
    EnterPreviewIn(window, album, 0);
    Action(window, "action_global_toggle_fullscreen")->trigger();
    QTRY_VERIFY(window.isFullScreen());
    QVERIFY(IsTopBarShown(window));  // always shown, the default
    QVERIFY(IsBottomBarShown(window));
    settings_->SetBarMode(LayoutBar::Top, BarMode::AutoHide);
    settings_->SetBarMode(LayoutBar::Bottom, BarMode::AutoHide);
    window.ApplySettings();
    QVERIFY(!ToolBar(window)->isVisible());
    QVERIFY(!IsBottomBarShown(window));
    QTest::keyClick(Preview(window), Qt::Key_Tab);  // shown as when auto-hidden
    QVERIFY(IsTopBarShown(window));
    QTest::keyClick(Preview(window), Qt::Key_Escape);  // out of full screen
    QTRY_VERIFY(!window.isFullScreen());
    QVERIFY(!ToolBar(window)->isVisible());  // auto-hidden out of it too
    QVERIFY(!IsBottomBarShown(window));

    QTest::keyClick(Preview(window), Qt::Key_Escape);  // to the thumbnails: shown always
    QVERIFY(!window.IsPreviewMode());
    Action(window, "action_global_toggle_fullscreen")->trigger();
    QTRY_VERIFY(window.isFullScreen());
    QVERIFY(IsTopBarShown(window));
    QVERIFY(window.statusBar()->isVisible());
}

void TestMainWindow::controlBars_thumbnailMode_shownWhateverTheLayout()
{
    // docs/milestones/M28-layout.md, 設計重點 4 (M28-01): the thumbnail mode
    // shows its bars always, as in 1.3.0, in full screen too; the layout is
    // the preview and the reading modes'.
    settings_->SetBarMode(LayoutBar::Top, BarMode::AutoHide);
    settings_->SetBarMode(LayoutBar::Bottom, BarMode::AutoHide);
    const QString album = Data(QStringLiteral("畫冊"));
    CreateImages(album, {QStringLiteral("001.png"), QStringLiteral("002.png")});
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    NavigateAndWait(window, album);
    ShowWithFocusInList(window);
    QVERIFY(IsTopBarShown(window));
    QVERIFY(window.statusBar()->isVisible());
    EnterPreviewIn(window, album, 0);
    QVERIFY(!ToolBar(window)->isVisible());
    QVERIFY(!IsBottomBarShown(window));
    QTest::keyClick(Preview(window), Qt::Key_Escape);
    QVERIFY(!window.IsPreviewMode());
    QVERIFY(IsTopBarShown(window));
    QVERIFY(window.statusBar()->isVisible());
    Action(window, "action_global_toggle_fullscreen")->trigger();
    QTRY_VERIFY(window.isFullScreen());
    QVERIFY(IsTopBarShown(window));
    QVERIFY(window.statusBar()->isVisible());
}

void TestMainWindow::layoutMenu_previewAndReadingModesOnly_aCheckForEachBar()
{
    // docs/milestones/M28-layout.md, 設計重點 6, 圖 2 (M28-02): above the
    // bookmarks bar, in the preview and the reading modes only (the thumbnail
    // mode's bars show always); a check for each bar, checked when it always
    // shows, each with its letter. The left bar third, auto-hidden by default
    // (docs/milestones/M28.5-left-bar.md, 圖 6).
    settings_->SetBarMode(LayoutBar::Bottom, BarMode::AutoHide);
    MainWindow window(*settings_, paths_);
    const QMenu* menu = Menu(window, "menuLayout");
    const QList<QAction*> items = Menu(window, "menuView")->actions();
    // The folder tree between (docs/milestones/M28.5-left-bar.md, 圖 6); the
    // control bars (each page mode's) before it since M32.5 (docs/milestones/
    // M32.5-interface-structure.md, 工作項目 3).
    const qsizetype layout = items.indexOf(menu->menuAction());
    QVERIFY(layout >= 0);
    QCOMPARE(items.mid(layout + 1, 4),
             (QList<QAction*>{Action(window, "action_preview_mode_toggle_control_bars"),
                              Action(window, "action_reading_mode_toggle_control_bars"),
                              Action(window, "action_global_toggle_folder_tree"),
                              Action(window, "action_global_toggle_bookmarks_bar")}));
    QCOMPARE(MnemonicOf(menu->title()), QChar(u'Y'));
    QVERIFY(!menu->menuAction()->isVisible());  // the thumbnail mode
    EnterPreviewAt(window, 2);
    QVERIFY(menu->menuAction()->isVisible());
    QCOMPARE(ShownItemsAndSeparators(menu),
             (QStringList{"actionLayoutTopBar", "actionLayoutBottomBar", "actionLayoutLeftBar"}));
    QAction* top = Action(window, "actionLayoutTopBar");
    QAction* bottom = Action(window, "actionLayoutBottomBar");
    QAction* left = Action(window, "actionLayoutLeftBar");
    // Saying what the check means since M32.5 (docs/milestones/
    // M32.5-interface-structure.md, 工作項目 3, R2-U112).
    QCOMPARE(top->text(), QStringLiteral("Always Show the &Top Bar"));
    QCOMPARE(bottom->text(), QStringLiteral("Always Show the &Bottom Bar"));
    QCOMPARE(left->text(), QStringLiteral("Always Show the &Left Bar"));
    QVERIFY(top->isCheckable() && bottom->isCheckable() && left->isCheckable());
    QVERIFY(top->isChecked());
    QVERIFY(!bottom->isChecked());
    QVERIFY(!left->isChecked());
    Action(window, "action_global_toggle_reading_mode")->trigger();
    QTRY_VERIFY(window.IsReadingMode());
    QVERIFY(menu->menuAction()->isVisible());
}

void TestMainWindow::layoutMenu_checked_appliedAtOnceAndWritten()
{
    // 設計重點 6.3: the setting itself, as in the settings dialog.
    const QString album = Data(QStringLiteral("畫冊"));
    CreateImages(album, {QStringLiteral("001.png"), QStringLiteral("002.png")});
    {
        MainWindow window(*settings_, paths_);
        EnterPreviewIn(window, album, 0);
        Action(window, "actionLayoutTopBar")->trigger();  // unchecked
        QCOMPARE(settings_->GetBarMode(LayoutBar::Top), BarMode::AutoHide);
        QVERIFY(!Action(window, "actionLayoutTopBar")->isChecked());
        QVERIFY(!ToolBar(window)->isVisible());
        QVERIFY(IsBottomBarShown(window));
        Action(window, "actionLayoutBottomBar")->trigger();
        QCOMPARE(settings_->GetBarMode(LayoutBar::Bottom), BarMode::AutoHide);
        QVERIFY(!IsBottomBarShown(window));
        Action(window, "actionLayoutTopBar")->trigger();  // checked again
        QCOMPARE(settings_->GetBarMode(LayoutBar::Top), BarMode::Shown);
        QVERIFY(IsTopBarShown(window));
        Action(window, "actionLayoutLeftBar")->trigger();  // M28.5: checked
        QCOMPARE(settings_->GetBarMode(LayoutBar::Left), BarMode::Shown);
        QVERIFY(Action(window, "actionLayoutLeftBar")->isChecked());
        window.close();
    }
    Settings reloaded(paths_.GetSettingsFile());
    QVERIFY(reloaded.Load().file_existed);
    QCOMPARE(reloaded.GetBarMode(LayoutBar::Top), BarMode::Shown);
    QCOMPARE(reloaded.GetBarMode(LayoutBar::Bottom), BarMode::AutoHide);
    QCOMPARE(reloaded.GetBarMode(LayoutBar::Left), BarMode::Shown);
}

void TestMainWindow::iconBar_thumbnailMode_shownBesideTheThumbnailsWhateverTheLayout()
{
    // docs/milestones/M28.5-left-bar.md, 設計重點 1.1, 2.2 (M28-03): at the
    // left of the content, from under the top bars to over the status bar,
    // the thumbnails beside it; the thumbnail mode shows it always, the
    // layout auto-hiding it (the default) or not, in full screen too. The
    // folder tree's button on it, named in its tooltip.
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    QWidget* central = window.centralWidget();
    QWidget* bar = IconBarOf(window);
    QVERIFY(bar != nullptr);
    QVERIFY(bar->isVisible());
    QCOMPARE(bar->parentWidget(), central);
    QVERIFY(bar->width() > 0);
    QCOMPARE(bar->geometry(), QRect(0, 0, bar->width(), central->height()));
    QCOMPARE(central->geometry().top(), ToolBar(window)->geometry().bottom() + 1);
    QCOMPARE(central->geometry().bottom() + 1, window.statusBar()->geometry().top());
    QCOMPARE(List(window)->mapTo(central, QPoint(0, 0)).x(), bar->width());
    auto* button =
        bar->findChild<QToolButton*>(QStringLiteral("action_global_toggle_folder_treeButton"));
    QVERIFY(button != nullptr);
    QVERIFY(button->isCheckable());
    QVERIFY(!button->isChecked());
    QVERIFY(!button->icon().isNull());
    QCOMPARE(button->toolTip(), QStringLiteral("Folder Tree"));

    window.showFullScreen();
    QTRY_VERIFY(window.isFullScreen());
    QVERIFY(bar->isVisible());
    QCOMPARE(List(window)->mapTo(central, QPoint(0, 0)).x(), bar->width());
}

void TestMainWindow::iconBar_shownByTheLayout_besideThePageAboveItsSlider()
{
    // 設計重點 1.1, 2.1: shown always by the layout, the page beside it; the
    // page slider under it, as wide as the window as the status bar is
    // (M28.5-02), the panel pinned beside it too; in both modes of pages and
    // in full screen; auto-hidden from the menu, gone at once, the page
    // taking its room.
    settings_->SetBarMode(LayoutBar::Left, BarMode::Shown);
    const QString album = Data(QStringLiteral("畫冊"));
    CreateImages(album, {QStringLiteral("001.png"), QStringLiteral("002.png")});
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    EnterPreviewIn(window, album, 0);
    window.layout()->activate();
    QWidget* central = window.centralWidget();
    QWidget* bar = IconBarOf(window);
    auto* slider_bar = window.findChild<QWidget*>(QStringLiteral("pageSliderBar"));
    const auto under_all = [central, slider_bar] {
        return slider_bar->geometry() == QRect(0, central->height() - slider_bar->height(),
                                               central->width(), slider_bar->height());
    };
    QVERIFY(bar->isVisible());
    QVERIFY(slider_bar->isVisible());
    QVERIFY(under_all());
    QCOMPARE(bar->geometry(), QRect(0, 0, bar->width(), slider_bar->y()));
    QCOMPARE(Preview(window)->mapTo(central, QPoint(0, 0)).x(), bar->width());
    QCOMPARE(Preview(window)->geometry().bottom() + 1, slider_bar->y());
    // The panel pinned beside it: the page beside the panel, the slider under
    // both.
    QTest::mouseClick(FolderTreeButton(window), Qt::LeftButton);
    Action(window, "actionPinPanel")->trigger();
    QWidget* panel = PanelOf(window);
    QVERIFY(panel->isVisible());
    QCOMPARE(panel->geometry(), QRect(bar->width(), 0, panel->width(), slider_bar->y()));
    QCOMPARE(Preview(window)->mapTo(central, QPoint(0, 0)).x(), bar->width() + panel->width());
    QVERIFY(under_all());

    Action(window, "action_global_toggle_reading_mode")->trigger();
    QTRY_VERIFY(window.IsReadingMode());
    QVERIFY(bar->isVisible());
    QCOMPARE(Reading(window)->mapTo(central, QPoint(0, 0)).x(), bar->width() + panel->width());
    QVERIFY(under_all());
    window.showFullScreen();
    QTRY_VERIFY(window.isFullScreen());
    QVERIFY(bar->isVisible());
    QTRY_VERIFY(under_all());
    QCOMPARE(bar->geometry(), QRect(0, 0, bar->width(), slider_bar->y()));

    Action(window, "actionLayoutLeftBar")->trigger();  // auto-hidden
    QVERIFY(!bar->isVisible());
    QCOMPARE(Reading(window)->mapTo(central, QPoint(0, 0)).x(), 0);
}

void TestMainWindow::iconBar_autoHidden_floatsAtTheLeftEdgeWithoutMovingThePage()
{
    // 設計重點 2.3: auto-hidden (the default), the page and its slider take
    // its room; the mouse at the left edge a moment shows it over the page,
    // which keeps its size and place; away from it, hidden after a while.
    const QString album = Data(QStringLiteral("大圖"));
    QVERIFY(QDir().mkpath(album));
    CreateStripedImage(album + QStringLiteral("/001.png"));
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    EnterPreviewIn(window, album, 0);
    window.layout()->activate();
    QWidget* central = window.centralWidget();
    QWidget* bar = IconBarOf(window);
    QVERIFY(!bar->isVisible());
    QCOMPARE(Preview(window)->mapTo(central, QPoint(0, 0)).x(), 0);
    const QRect page = Preview(window)->geometry();
    const double scale = Preview(window)->GetGeometry().GetScale();
    QWidget* viewport = Preview(window)->viewport();

    MoveMouseTo(viewport, QPoint(2, 300));
    QTRY_VERIFY(bar->isVisible());
    // Above the page slider (M28.5-02).
    auto* slider_bar = window.findChild<QWidget*>(QStringLiteral("pageSliderBar"));
    QCOMPARE(bar->geometry(), QRect(0, 0, bar->width(), slider_bar->y()));
    QCOMPARE(Preview(window)->geometry(), page);
    QCOMPARE(Preview(window)->GetGeometry().GetScale(), scale);
    // Away from it: hidden after a while, the page where it was.
    MoveMouseTo(viewport, QPoint(400, 300));
    QTRY_VERIFY(!bar->isVisible());
    QCOMPARE(Preview(window)->geometry(), page);
    QCOMPARE(Preview(window)->GetGeometry().GetScale(), scale);
}

void TestMainWindow::iconBar_tab_showsAndHidesItWithTheOtherAutoHiddenBars()
{
    // 設計重點 2.3: Tab shows the auto-hidden left bar over the page, and
    // hides it again, as the other auto-hidden bars (M28-04); those shown by
    // the layout stay as they are.
    const QString album = Data(QStringLiteral("畫冊"));
    CreateImages(album, {QStringLiteral("001.png"), QStringLiteral("002.png")});
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    EnterPreviewIn(window, album, 0);
    window.layout()->activate();
    QWidget* bar = IconBarOf(window);
    const QRect page = Preview(window)->geometry();
    QVERIFY(!bar->isVisible());
    QTest::keyClick(Preview(window), Qt::Key_Tab);
    QVERIFY(bar->isVisible());
    QVERIFY(IsTopBarShown(window));
    QVERIFY(IsBottomBarShown(window));
    QCOMPARE(Preview(window)->geometry(), page);
    QTest::keyClick(Preview(window), Qt::Key_Tab);
    QVERIFY(!bar->isVisible());
    QVERIFY(IsTopBarShown(window));
    QVERIFY(QApplication::focusWidget() == Preview(window));  // the keys stay with the page
}

void TestMainWindow::iconBar_autoHidden_overThePageOnlyNotCalledFromItsSlider()
{
    // M28.5-02 (設計重點 1.1, 2.5): auto-hidden, the bottom bar shown (the
    // defaults): the page slider as wide as the window, its first page at
    // the left edge; the mouse there does not call the left bar out, which
    // floats over the page only, above the slider.
    const QString album = Data(QStringLiteral("畫冊"));
    CreateImages(album, {QStringLiteral("001.png"), QStringLiteral("002.png")});
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    EnterPreviewIn(window, album, 0);
    window.layout()->activate();
    QWidget* bar = IconBarOf(window);
    auto* slider_bar = window.findChild<QWidget*>(QStringLiteral("pageSliderBar"));
    QCOMPARE(slider_bar->x(), 0);
    QCOMPARE(slider_bar->width(), window.centralWidget()->width());
    MoveMouseTo(slider_bar, QPoint(2, slider_bar->height() / 2));
    QVERIFY(!window.IsAboutToFloat(LayoutBar::Left));
    QVERIFY(!bar->isVisible());

    // From the page's left edge: over the page, above the slider.
    MoveMouseTo(Preview(window)->viewport(), QPoint(2, 300));
    QVERIFY(window.IsAboutToFloat(LayoutBar::Left));
    QTRY_VERIFY(bar->isVisible());
    QCOMPARE(bar->geometry().bottom() + 1, slider_bar->y());
}

void TestMainWindow::controlBars_corners_theTopAndBottomOnesNotTheLeftOne()
{
    // M28.5-02 (設計重點 2.5): every bar auto-hidden, none shown: the left
    // edge's ends, at the top and the bottom bars' places, call those out,
    // not the left one (the menus at the top-left corner, the page slider's
    // first page at the bottom-left); between them, the left one.
    settings_->SetBarMode(LayoutBar::Top, BarMode::AutoHide);
    settings_->SetBarMode(LayoutBar::Bottom, BarMode::AutoHide);
    const QString album = Data(QStringLiteral("畫冊"));
    CreateImages(album, {QStringLiteral("001.png"), QStringLiteral("002.png")});
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    EnterPreviewIn(window, album, 0);
    window.layout()->activate();
    QWidget* bar = IconBarOf(window);
    QVERIFY(!IsTopBarShown(window) && !IsBottomBarShown(window) && !bar->isVisible());

    MoveMouseTo(&window, QPoint(2, 2));
    QVERIFY(window.IsAboutToFloat(LayoutBar::Top));
    QVERIFY(!window.IsAboutToFloat(LayoutBar::Left));
    QTRY_VERIFY(IsTopBarShown(window));
    QVERIFY(!bar->isVisible());
    MoveMouseTo(&window, QPoint(400, 300));
    QTRY_VERIFY(!ToolBar(window)->isVisible());

    MoveMouseTo(&window, QPoint(2, window.height() - 3));
    QVERIFY(window.IsAboutToFloat(LayoutBar::Bottom));
    QVERIFY(!window.IsAboutToFloat(LayoutBar::Left));
    QTRY_VERIFY(IsBottomBarShown(window));
    QVERIFY(!bar->isVisible());
    MoveMouseTo(&window, QPoint(400, 300));
    QTRY_VERIFY(!window.statusBar()->isVisible());

    MoveMouseTo(&window, QPoint(2, 300));
    QVERIFY(window.IsAboutToFloat(LayoutBar::Left));
    QVERIFY(!window.IsAboutToFloat(LayoutBar::Top));
    QVERIFY(!window.IsAboutToFloat(LayoutBar::Bottom));
}

void TestMainWindow::controlBars_overTheLeftBarShown_noOtherCalledOut()
{
    // M28.5-02 (設計重點 2.5): the mouse over the left bar shown, floating
    // or by the layout, calls no hidden bar out where their places are: its
    // top at the top bar's (its button there), its bottom at the bottom
    // bar's; beside it, along the edges, they float.
    settings_->SetBarMode(LayoutBar::Top, BarMode::AutoHide);
    settings_->SetBarMode(LayoutBar::Bottom, BarMode::AutoHide);
    const QString album = Data(QStringLiteral("畫冊"));
    CreateImages(album, {QStringLiteral("001.png"), QStringLiteral("002.png")});
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    EnterPreviewIn(window, album, 0);
    window.layout()->activate();
    QWidget* bar = IconBarOf(window);
    MoveMouseTo(&window, QPoint(2, 300));
    QTRY_VERIFY(bar->isVisible());
    QCOMPARE(bar->geometry().height(), window.centralWidget()->height());  // the others hidden
    MoveMouseTo(&window, QPoint(2, 2));
    QVERIFY(!window.IsAboutToFloat(LayoutBar::Top));
    MoveMouseTo(&window, QPoint(2, window.height() - 3));
    QVERIFY(!window.IsAboutToFloat(LayoutBar::Bottom));
    QVERIFY(bar->isVisible());
    MoveMouseTo(&window, QPoint(bar->width() + 100, 2));
    QVERIFY(window.IsAboutToFloat(LayoutBar::Top));

    // Shown by the layout, the same.
    settings_->SetBarMode(LayoutBar::Left, BarMode::Shown);
    window.ApplySettings();
    MoveMouseTo(&window, QPoint(400, 300));
    QTRY_VERIFY(!ToolBar(window)->isVisible());
    QVERIFY(bar->isVisible());
    MoveMouseTo(&window, QPoint(2, 2));
    QVERIFY(!window.IsAboutToFloat(LayoutBar::Top));
    MoveMouseTo(&window, QPoint(2, window.height() - 3));
    QVERIFY(!window.IsAboutToFloat(LayoutBar::Bottom));
    MoveMouseTo(&window, QPoint(bar->width() + 100, window.height() - 3));
    QVERIFY(window.IsAboutToFloat(LayoutBar::Bottom));
}

void TestMainWindow::controlBars_leftBarFloating_theFloatingOnesStayAndHideTogether()
{
    // M28.5-03, M28.5-07 (設計重點 2.6): every bar auto-hidden; while the left
    // bar floats, the bottom and the top ones called out beside it stay,
    // hidden with it (its height changed once by each, as they floated);
    // the mouse over any of them, they all stay, hidden together once it
    // left them all, also while it moves over the page (code review: the
    // whiles of those waiting started again by each move, as the whiles
    // went by one after another).
    settings_->SetBarMode(LayoutBar::Top, BarMode::AutoHide);
    settings_->SetBarMode(LayoutBar::Bottom, BarMode::AutoHide);
    const QString album = Data(QStringLiteral("畫冊"));
    CreateImages(album, {QStringLiteral("001.png"), QStringLiteral("002.png")});
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    EnterPreviewIn(window, album, 0);
    window.layout()->activate();
    QWidget* bar = IconBarOf(window);
    HideRecorder recorder;
    for (QWidget* widget :
         {bar, static_cast<QWidget*>(ToolBar(window)), static_cast<QWidget*>(window.statusBar())}) {
        widget->installEventFilter(&recorder);
    }
    MoveMouseTo(&window, QPoint(2, 300));
    QTRY_VERIFY(bar->isVisible());
    MoveMouseTo(&window, QPoint(300, window.height() - 3));
    QTRY_VERIFY(IsBottomBarShown(window));
    // The bottom one's while (to be hidden) goes by as the top one floats.
    MoveMouseTo(&window, QPoint(300, 2));
    QTRY_VERIFY(IsTopBarShown(window));
    MoveMouseTo(&window, QPoint(2, 300));  // back over the left one
    QVERIFY(bar->isVisible());
    MoveMouseTo(&window, QPoint(400, 300));  // away from them all
    QTRY_VERIFY(!bar->isVisible());
    QVERIFY(!ToolBar(window)->isVisible());
    QVERIFY(!IsBottomBarShown(window));
    QCOMPARE(recorder.hidden.size(), 3);
    QCOMPARE(recorder.hidden.first(), bar);  // none before it

    // The mouse over the bottom one as the whiles of the left and the top
    // ones go by: they all stay.
    MoveMouseTo(&window, QPoint(2, 300));
    QTRY_VERIFY(bar->isVisible());
    MoveMouseTo(&window, QPoint(300, 2));
    QTRY_VERIFY(IsTopBarShown(window));
    MoveMouseTo(&window, QPoint(300, window.height() - 3));
    QTRY_VERIFY(IsBottomBarShown(window));
    recorder.hidden.clear();
    QTRY_VERIFY(!window.IsAboutToHide(LayoutBar::Left) && !window.IsAboutToHide(LayoutBar::Top));
    QVERIFY(bar->isVisible());
    QVERIFY(IsTopBarShown(window));
    QVERIFY(IsBottomBarShown(window));
    QVERIFY(recorder.hidden.isEmpty());
    MoveMouseTo(&window, QPoint(400, 300));  // away from them all
    QTRY_VERIFY(!bar->isVisible());
    QVERIFY(!ToolBar(window)->isVisible());
    QVERIFY(!IsBottomBarShown(window));
    QCOMPARE(recorder.hidden.size(), 3);

    // Left one after another without stopping, their whiles going by one
    // after another as the mouse moves over the page (moved as each check
    // is made): hidden together all the same.
    MoveMouseTo(&window, QPoint(2, 300));
    QTRY_VERIFY(bar->isVisible());
    MoveMouseTo(&window, QPoint(300, 2));
    QTRY_VERIFY(IsTopBarShown(window));
    MoveMouseTo(&window, QPoint(300, window.height() - 3));
    QTRY_VERIFY(IsBottomBarShown(window));
    int moves = 0;
    const auto moved = [&window, &moves] {
        MoveMouseTo(&window, QPoint(400 + moves++ % 2 * 10, 300));
        return true;
    };
    QTRY_VERIFY_WITH_TIMEOUT(moved() && !bar->isVisible(), 3000);
    QVERIFY(moves > 2);
    QVERIFY(!ToolBar(window)->isVisible());
    QVERIFY(!IsBottomBarShown(window));
}

void TestMainWindow::leftPanel_iconClicked_opensAndClosesAFloatingPanel()
{
    // docs/milestones/M28.5-left-bar.md, 設計重點 3.1, 3.3, 3.6, 8 (圖 2):
    // its button opens the panel beside the icon bar, over the thumbnails,
    // which stay where they are, a shadow at its right edge; clicked again,
    // closed. Its title bar, one row (M28.5-16; two in M28.5-12): the title
    // (the location's name) and the pin at the right end, no other buttons.
    // Clicked, the keys stay with the thumbnails (設計重點 3.10).
    const QString album = Data(QStringLiteral("畫冊"));
    CreateImages(album, {QStringLiteral("001.png"), QStringLiteral("002.png")});
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    NavigateAndWait(window, album);
    ShowWithFocusInList(window);
    QWidget* central = window.centralWidget();
    QWidget* bar = IconBarOf(window);
    QWidget* panel = PanelOf(window);
    auto* shadow = window.findChild<QWidget*>(QStringLiteral("leftPanelShadow"));
    QVERIFY(!panel->isVisible());
    const QPoint list_at = List(window)->mapTo(central, QPoint(0, 0));
    QTest::mouseClick(FolderTreeButton(window), Qt::LeftButton);
    QVERIFY(panel->isVisible());
    QVERIFY(FolderTreeButton(window)->isChecked());
    QCOMPARE(panel->geometry(), QRect(bar->width(), 0, panel->width(), central->height()));
    QCOMPARE(List(window)->mapTo(central, QPoint(0, 0)), list_at);
    QVERIFY(shadow->isVisible());
    QCOMPARE(shadow->x(), panel->geometry().right() + 1);
    QVERIFY(List(window)->hasFocus());

    QCOMPARE(panel->findChild<ElidedLabel*>(QStringLiteral("leftPanelTitle"))->GetFullText(),
             QStringLiteral("畫冊"));
    // Side by side, the pin at the right end (whatever the fonts' widths:
    // offscreen has none); no other buttons.
    const auto* title_bar = panel->findChild<QWidget*>(QStringLiteral("leftPanelTitleBar"));
    QCOMPARE(title_bar->findChildren<QToolButton*>().size(), 1);
    const auto* pin = title_bar->findChild<QToolButton*>(QStringLiteral("actionPinPanelButton"));
    QVERIFY(pin != nullptr && pin->isVisible());
    const auto at = [title_bar](const QWidget* widget) {
        return QRect(widget->mapTo(title_bar, QPoint(0, 0)), widget->size());
    };
    const QRect title = at(title_bar->findChild<QWidget*>(QStringLiteral("leftPanelTitle")));
    QVERIFY(at(pin).left() > title.right());
    QVERIFY(title_bar->width() - 1 - at(pin).right() <= 4);
    QVERIFY(title.top() <= at(pin).center().y() && at(pin).center().y() <= title.bottom());
    QCOMPARE(Action(window, "actionPinPanel")->toolTip(),
             QStringLiteral("Pin: the panel stays open"));
    QVERIFY(Action(window, "actionPinPanel")->isCheckable());
    QVERIFY(!Action(window, "actionPinPanel")->isChecked());

    QTest::mouseClick(FolderTreeButton(window), Qt::LeftButton);
    QVERIFY(!panel->isVisible());
    QVERIFY(!shadow->isVisible());
    QVERIFY(!FolderTreeButton(window)->isChecked());
}

void TestMainWindow::leftPanel_notPinned_pressOutsideOrEscClosesItOnly()
{
    // 設計重點 3.3, 3.7: not pinned, a press of the mouse outside it (as the
    // system's, through the window) closes it, and on the content does
    // nothing else: no thumbnail selected, no page turned. Esc closes it
    // first, the mode staying.
    const QString album = Data(QStringLiteral("畫冊"));
    CreateImages(album,
                 {QStringLiteral("001.png"), QStringLiteral("002.png"), QStringLiteral("003.png")});
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    NavigateAndWait(window, album);
    ShowWithFocusInList(window);
    MakeCurrent(window, QStringLiteral("001.png"));
    QWidget* panel = PanelOf(window);
    QTest::mouseClick(FolderTreeButton(window), Qt::LeftButton);
    QVERIFY(panel->isVisible());
    // The last thumbnail, beside the panel.
    QListView* list = List(window);
    const QModelIndex last = list->model()->index(list->model()->rowCount() - 1, 0);
    const QPoint at = list->viewport()->mapTo(&window, list->visualRect(last).center());
    QVERIFY(at.x() > panel->mapTo(&window, QPoint(panel->width(), 0)).x());
    QTest::mouseClick(window.windowHandle(), Qt::LeftButton, Qt::NoModifier, at);
    QVERIFY(!panel->isVisible());
    QCOMPARE(list->currentIndex().data().toString(), QStringLiteral("001.png"));
    QCOMPARE(list->selectionModel()->selectedIndexes().size(), 1);
    QTest::mouseClick(FolderTreeButton(window), Qt::LeftButton);
    QVERIFY(panel->isVisible());
    QTest::keyClick(list, Qt::Key_Escape);
    QVERIFY(!panel->isVisible());

    // The preview mode, the bar shown always: the page not turned, Esc not
    // leaving it; the next press is the page's.
    settings_->SetBarMode(LayoutBar::Left, BarMode::Shown);
    window.ApplySettings();
    EnterPreviewIn(window, album, 0);
    QTest::mouseClick(FolderTreeButton(window), Qt::LeftButton);
    QVERIFY(panel->isVisible());
    // The half to the next page (right to left, the default: the left one),
    // beside the panel.
    const QPoint page = Preview(window)->mapTo(
        &window, QPoint(Preview(window)->width() / 2 - 20, Preview(window)->height() / 2));
    QVERIFY(page.x() > panel->mapTo(&window, QPoint(panel->width(), 0)).x());
    QTest::mouseClick(window.windowHandle(), Qt::LeftButton, Qt::NoModifier, page);
    QVERIFY(!panel->isVisible());
    QCOMPARE(Preview(window)->GetPageIndex(), 0);
    QTest::mouseClick(FolderTreeButton(window), Qt::LeftButton);
    QVERIFY(panel->isVisible());
    QTest::keyClick(Preview(window), Qt::Key_Escape);
    QVERIFY(!panel->isVisible());
    QVERIFY(window.IsPreviewMode());
    QTest::mouseClick(window.windowHandle(), Qt::LeftButton, Qt::NoModifier, page);
    QCOMPARE(Preview(window)->GetPageIndex(), 1);
}

void TestMainWindow::leftPanel_notPinned_viewMenuFolderTreeClosesIt()
{
    // Code review: open, not pinned, 檢視 → 資料夾樹 closes it: the press on
    // the menu bar that opens the menu leaves it open (closed by it, the
    // item would open it again). A menu bar of the system's (macOS) is not
    // pressed in the window.
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    NavigateAndWait(window, Data(QStringLiteral("作品A")));
    ShowWithFocusInList(window);
    QWidget* panel = PanelOf(window);
    QTest::mouseClick(FolderTreeButton(window), Qt::LeftButton);
    QVERIFY(panel->isVisible());
    if (!window.menuBar()->isNativeMenuBar()) {
        const QRect view = window.menuBar()->actionGeometry(Menu(window, "menuView")->menuAction());
        const QPoint at = window.menuBar()->mapTo(&window, view.center());
        QTest::mouseClick(window.windowHandle(), Qt::LeftButton, Qt::NoModifier, at);
        QVERIFY(panel->isVisible());
        if (QWidget* popup = QApplication::activePopupWidget()) {
            popup->close();
        }
    }
    Action(window, "action_global_toggle_folder_tree")->trigger();  // as its item does
    QVERIFY(!panel->isVisible());
}

void TestMainWindow::leftPanel_pinned_besideTheContentOpenUntilItsButton()
{
    // 設計重點 3.2, 3.3, 3.9: pinned with the bar shown always, it takes the
    // content's room (the thumbnails beside it), no shadow; a press outside
    // and Esc leave it open, the press the thumbnails'; its button closes
    // it. Pinned, whether it is open is remembered; not pinned, it is not.
    const QString album = Data(QStringLiteral("畫冊"));
    CreateImages(album,
                 {QStringLiteral("001.png"), QStringLiteral("002.png"), QStringLiteral("003.png")});
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    NavigateAndWait(window, album);
    ShowWithFocusInList(window);
    MakeCurrent(window, QStringLiteral("001.png"));
    QWidget* central = window.centralWidget();
    QWidget* bar = IconBarOf(window);
    QWidget* panel = PanelOf(window);
    auto* shadow = window.findChild<QWidget*>(QStringLiteral("leftPanelShadow"));
    QAction* pin = Action(window, "actionPinPanel");
    QTest::mouseClick(FolderTreeButton(window), Qt::LeftButton);
    pin->trigger();
    QVERIFY(pin->isChecked());
    QVERIFY(settings_->GetLeftPanelPinned());
    QCOMPARE(settings_->GetOpenLeftPanel(), LeftPanel::FolderTree);
    QVERIFY(panel->isVisible());
    QVERIFY(!shadow->isVisible());
    QCOMPARE(List(window)->mapTo(central, QPoint(0, 0)).x(), bar->width() + panel->width());

    QListView* list = List(window);
    const QModelIndex last = list->model()->index(list->model()->rowCount() - 1, 0);
    const QPoint at = list->viewport()->mapTo(&window, list->visualRect(last).center());
    QTest::mouseClick(window.windowHandle(), Qt::LeftButton, Qt::NoModifier, at);
    QVERIFY(panel->isVisible());
    QCOMPARE(list->currentIndex().data().toString(), QStringLiteral("003.png"));
    QTest::keyClick(list, Qt::Key_Escape);
    QVERIFY(panel->isVisible());
    QTest::mouseClick(FolderTreeButton(window), Qt::LeftButton);
    QVERIFY(!panel->isVisible());
    QCOMPARE(settings_->GetOpenLeftPanel(), LeftPanel::None);
    QCOMPARE(List(window)->mapTo(central, QPoint(0, 0)).x(), bar->width());

    QTest::mouseClick(FolderTreeButton(window), Qt::LeftButton);
    QCOMPARE(settings_->GetOpenLeftPanel(), LeftPanel::FolderTree);
    pin->trigger();  // not pinned: floating again, not remembered open
    QVERIFY(!settings_->GetLeftPanelPinned());
    QCOMPARE(settings_->GetOpenLeftPanel(), LeftPanel::None);
    QVERIFY(panel->isVisible());
    QVERIFY(shadow->isVisible());
    QCOMPARE(List(window)->mapTo(central, QPoint(0, 0)).x(), bar->width());
}

void TestMainWindow::leftPanel_autoHiddenBar_goesWithItOrPinnedComesBackWithIt()
{
    // 設計重點 3.3 (圖 4): the bar auto-hidden (the default in the modes of
    // pages), its panel floats over the page with it, which stays where it
    // is, pinned or not. Not pinned, closed when the bar hides; pinned,
    // hidden with it, open still, and shown again when it floats again.
    const QString album = Data(QStringLiteral("大圖"));
    QVERIFY(QDir().mkpath(album));
    CreateStripedImage(album + QStringLiteral("/001.png"));
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    EnterPreviewIn(window, album, 0);
    window.layout()->activate();
    QWidget* bar = IconBarOf(window);
    QWidget* panel = PanelOf(window);
    const QRect page = Preview(window)->geometry();
    QWidget* viewport = Preview(window)->viewport();
    MoveMouseTo(viewport, QPoint(2, 300));
    QTRY_VERIFY(bar->isVisible());
    QTest::mouseClick(FolderTreeButton(window), Qt::LeftButton);
    QVERIFY(panel->isVisible());
    QCOMPARE(panel->x(), bar->width());
    QCOMPARE(Preview(window)->geometry(), page);
    MoveMouseTo(viewport, QPoint(600, 300));
    QTRY_VERIFY(!bar->isVisible());
    QVERIFY(!panel->isVisible());
    QVERIFY(!FolderTreeButton(window)->isChecked());

    MoveMouseTo(viewport, QPoint(2, 300));
    QTRY_VERIFY(bar->isVisible());
    QTest::mouseClick(FolderTreeButton(window), Qt::LeftButton);
    Action(window, "actionPinPanel")->trigger();
    QVERIFY(panel->isVisible());
    QCOMPARE(Preview(window)->geometry(), page);
    MoveMouseTo(viewport, QPoint(600, 300));
    QTRY_VERIFY(!bar->isVisible());
    QVERIFY(!panel->isVisible());
    QVERIFY(FolderTreeButton(window)->isChecked());
    MoveMouseTo(viewport, QPoint(2, 300));
    QTRY_VERIFY(bar->isVisible());
    QVERIFY(panel->isVisible());
    QCOMPARE(Preview(window)->geometry(), page);
}

void TestMainWindow::leftPanel_width_draggedWithinItsLimitsAndRemembered()
{
    // 設計重點 3.5: its right edge dragged; no narrower than its title bar
    // needs, its buttons all there; no wider than half the window;
    // remembered once let go.
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    QTest::mouseClick(FolderTreeButton(window), Qt::LeftButton);
    QWidget* panel = PanelOf(window);
    QWidget* sash = panel->findChild<QWidget*>(QStringLiteral("leftPanelSash"));
    QCOMPARE(sash->geometry().right(), panel->width() - 1);
    QCOMPARE(sash->cursor().shape(), Qt::SizeHorCursor);
    const int start = panel->width();
    const QPoint grip = sash->mapToGlobal(sash->rect().center());
    const auto drag_to = [sash](QPoint global) {
        QTest::mouseMove(sash, sash->mapFromGlobal(global));
    };
    QTest::mousePress(sash, Qt::LeftButton, Qt::NoModifier, sash->rect().center());
    drag_to(grip + QPoint(60, 0));
    QCOMPARE(panel->width(), start + 60);
    QVERIFY(settings_->GetLeftPanelWidth() == 0);  // not yet
    drag_to(grip - QPoint(start, 0));
    QCOMPARE(panel->width(), static_cast<SidePanel*>(panel)->GetMinimumWidth());
    QVERIFY(panel->width() < start + 60);
    // Those shown: the tree's find bar is closed (its own test,
    // folderTree_find_narrowPanel_wideEnoughForTheBarWhileOpen).
    for (const QToolButton* button : panel->findChildren<QToolButton*>()) {
        if (!button->isVisibleTo(panel)) {
            continue;
        }
        QVERIFY2(button->mapTo(panel, QPoint(button->width(), 0)).x() <= panel->width(),
                 qPrintable(button->objectName()));
    }
    drag_to(grip + QPoint(2000, 0));
    QCOMPARE(panel->width(), window.width() / 2);
    QTest::mouseRelease(sash, Qt::LeftButton, Qt::NoModifier,
                        sash->mapFromGlobal(grip + QPoint(2000, 0)));
    QCOMPARE(settings_->GetLeftPanelWidth(), window.width() / 2);
}

void TestMainWindow::leftPanel_pinnedAndOpen_openAgainAtTheStart()
{
    // 設計重點 3.9: pinned and open when the program was closed, open again,
    // as wide as it was; not pinned, never.
    settings_->SetLeftPanelPinned(true);
    settings_->SetOpenLeftPanel(LeftPanel::FolderTree);
    settings_->SetLeftPanelWidth(300);
    {
        MainWindow window(*settings_, paths_);
        window.resize(800, 600);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        QWidget* panel = PanelOf(window);
        QVERIFY(panel->isVisible());
        QCOMPARE(panel->width(), 300);
        QVERIFY(FolderTreeButton(window)->isChecked());
        QVERIFY(Action(window, "actionPinPanel")->isChecked());
        QCOMPARE(List(window)->mapTo(window.centralWidget(), QPoint(0, 0)).x(),
                 IconBarOf(window)->width() + 300);
    }
    settings_->SetLeftPanelPinned(false);
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    QVERIFY(!PanelOf(window)->isVisible());
    QVERIFY(!FolderTreeButton(window)->isChecked());
}

void TestMainWindow::folderTreeAction_menuAndKey_eachModeTheBarFloatsWithIt()
{
    // docs/milestones/M28.5-left-bar.md, 設計重點 10 (圖 6): 檢視 → 資料夾樹
    // after Layout, before the bookmarks bar, in the three modes; checked
    // while the panel is open. No key unless one is set (待確認問題 5 的 C):
    // then the icon's tooltip has it. The left bar auto-hidden, it floats
    // with the panel opened by the key, the keys in the tree; hidden as
    // usual once the panel is closed.
    const QString album = Data(QStringLiteral("條漫"));
    CreateImages(album, {QStringLiteral("001.png"), QStringLiteral("002.png")});
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    QAction* action = Action(window, "action_global_toggle_folder_tree");
    const QList<QAction*> items = Menu(window, "menuView")->actions();
    // The control bars (each page mode's) between since M32.5
    // (docs/milestones/M32.5-interface-structure.md, 工作項目 3).
    const qsizetype layout = items.indexOf(Menu(window, "menuLayout")->menuAction());
    QCOMPARE(items.indexOf(action), layout + 3);
    QCOMPARE(items.indexOf(Action(window, "action_global_toggle_bookmarks_bar")), layout + 4);
    QCOMPARE(action->text(), QStringLiteral("F&older Tree"));
    QVERIFY(action->isCheckable());
    QVERIFY(action->isVisible());  // the thumbnail mode
    QVERIFY(action->shortcuts().isEmpty());
    QCOMPARE(action->toolTip(), QStringLiteral("Folder Tree"));
    QTest::mouseClick(FolderTreeButton(window), Qt::LeftButton);
    QVERIFY(action->isChecked());
    QTest::mouseClick(FolderTreeButton(window), Qt::LeftButton);
    QVERIFY(!action->isChecked());
    KeyboardShortcutManager& shortcuts = window.GetShortcuts();
    QVERIFY(shortcuts.SetShortcuts(KeyContext::Global, KeyAction::ToggleFolderTree,
                                   {QKeySequence(QStringLiteral("Ctrl+Shift+F9"))}));
    QCOMPARE(action->toolTip(), NameAndKey(QStringLiteral("Folder Tree"), "Ctrl+Shift+F9"));

    EnterPreviewIn(window, album, 0);
    QVERIFY(action->isVisible());
    QWidget* bar = IconBarOf(window);
    QWidget* panel = PanelOf(window);
    auto* tree = window.findChild<QTreeView*>(QStringLiteral("folderTree"));
    QVERIFY(!bar->isVisible());
    QTest::keyClick(Preview(window), Qt::Key_F9, Qt::ControlModifier | Qt::ShiftModifier);
    QVERIFY(bar->isVisible());
    QVERIFY(panel->isVisible());
    QVERIFY(action->isChecked());
    QVERIFY(tree->hasFocus());
    QTest::keyClick(tree, Qt::Key_F9, Qt::ControlModifier | Qt::ShiftModifier);
    QVERIFY(!panel->isVisible());
    QVERIFY(!action->isChecked());
    QTRY_VERIFY(!bar->isVisible());
    Action(window, "action_global_toggle_reading_mode")->trigger();
    QTRY_VERIFY(window.IsReadingMode());
    QVERIFY(action->isVisible());
}

void TestMainWindow::immersiveMode_entered_fullScreenEveryBarAutoHidden()
{
    // docs/milestones/M28.5-left-bar.md, 設計重點 11.1 (圖 6): after Full
    // Screen in the View menu, checked while in it. Shift+F11 in the preview
    // mode: full screen, every bar auto-hidden whatever the layout (here all
    // shown), floating by Tab and at the edges; the pinned panel hidden with
    // the left bar, back with it.
    const QString album = Data(QStringLiteral("畫冊"));
    CreateImages(album, {QStringLiteral("001.png"), QStringLiteral("002.png")});
    settings_->SetBarMode(LayoutBar::Left, BarMode::Shown);
    settings_->SetLeftPanelPinned(true);
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    QAction* immersive = Action(window, "action_global_toggle_immersive_mode");
    const QList<QAction*> items = Menu(window, "menuView")->actions();
    QCOMPARE(items.indexOf(immersive),
             items.indexOf(Action(window, "action_global_toggle_fullscreen")) + 1);
    QCOMPARE(immersive->text(), QStringLiteral("Immersive &Mode"));
    QVERIFY(immersive->isCheckable());
    EnterPreviewIn(window, album, 0);
    // A letter of its own there (I is zooming in's).
    for (const QAction* action : items) {
        QVERIFY2(action == immersive || !action->isVisible() || MnemonicOf(action->text()) != u'M',
                 qPrintable(action->text()));
    }
    QTest::mouseClick(FolderTreeButton(window), Qt::LeftButton);
    QWidget* bar = IconBarOf(window);
    QWidget* panel = PanelOf(window);
    QVERIFY(panel->isVisible());
    QVERIFY(IsTopBarShown(window));
    QTest::keyClick(Preview(window), Qt::Key_F11, Qt::ShiftModifier);
    QVERIFY(immersive->isChecked());
    QTRY_VERIFY(window.isFullScreen());
    QVERIFY(!ToolBar(window)->isVisible());
    QVERIFY(!IsBottomBarShown(window));
    QVERIFY(!bar->isVisible());
    QVERIFY(!panel->isVisible());
    QVERIFY(FolderTreeButton(window)->isChecked());  // open still: pinned
    QTest::keyClick(Preview(window), Qt::Key_Tab);
    QVERIFY(IsTopBarShown(window));
    QVERIFY(IsBottomBarShown(window));
    QVERIFY(bar->isVisible());
    QVERIFY(panel->isVisible());
    QTest::keyClick(Preview(window), Qt::Key_Tab);
    QVERIFY(!ToolBar(window)->isVisible());
    QVERIFY(!panel->isVisible());
    MoveMouseTo(Preview(window)->viewport(), QPoint(2, 300));
    QTRY_VERIFY(bar->isVisible());
    QVERIFY(panel->isVisible());
}

void TestMainWindow::immersiveMode_left_eachWayBackToTheWindowBefore()
{
    // 設計重點 11.2, 11.3: Shift+F11 again, Esc (before full screen or the
    // mode) or F11: back to the window as before, full screen or not, the
    // bars as the layout has them. Kept between the modes of pages (and the
    // thumbnail mode, M28.5-17: the test after this one).
    const QString album = Data(QStringLiteral("畫冊"));
    CreateImages(album, {QStringLiteral("001.png"), QStringLiteral("002.png")});
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    EnterPreviewIn(window, album, 0);
    QAction* immersive = Action(window, "action_global_toggle_immersive_mode");
    QVERIFY(immersive->isEnabled());
    QTest::keyClick(Preview(window), Qt::Key_F11, Qt::ShiftModifier);
    QTRY_VERIFY(window.isFullScreen());
    QVERIFY(!ToolBar(window)->isVisible());
    QTest::keyClick(Preview(window), Qt::Key_F11, Qt::ShiftModifier);  // again
    QTRY_VERIFY(!window.isFullScreen());
    QVERIFY(!immersive->isChecked());
    QVERIFY(IsTopBarShown(window));  // the layout's: shown
    QVERIFY(IsBottomBarShown(window));

    QTest::keyClick(Preview(window), Qt::Key_F11, Qt::ShiftModifier);
    QTRY_VERIFY(window.isFullScreen());
    QTest::keyClick(Preview(window), Qt::Key_Escape);  // out of it, the mode kept
    QTRY_VERIFY(!window.isFullScreen());
    QVERIFY(!immersive->isChecked());
    QVERIFY(window.IsPreviewMode());

    QTest::keyClick(Preview(window), Qt::Key_F11, Qt::ShiftModifier);
    QTRY_VERIFY(window.isFullScreen());
    QTest::keyClick(Preview(window), Qt::Key_F11);  // full screen's key
    QTRY_VERIFY(!window.isFullScreen());
    QVERIFY(!immersive->isChecked());
    QVERIFY(IsTopBarShown(window));
    // Out of full screen by the system (Windows+Down): out of it too.
    QTest::keyClick(Preview(window), Qt::Key_F11, Qt::ShiftModifier);
    QTRY_VERIFY(window.isFullScreen());
    window.setWindowState(window.windowState() & ~Qt::WindowFullScreen);
    QVERIFY(!immersive->isChecked());
    QVERIFY(IsTopBarShown(window));

    // From full screen: full screen after, the bars as the layout has them.
    Action(window, "action_global_toggle_fullscreen")->trigger();
    QTRY_VERIFY(window.isFullScreen());
    QVERIFY(IsTopBarShown(window));
    QTest::keyClick(Preview(window), Qt::Key_F11, Qt::ShiftModifier);
    QVERIFY(immersive->isChecked());
    QVERIFY(!ToolBar(window)->isVisible());
    QTest::keyClick(Preview(window), Qt::Key_Escape);
    QVERIFY(!immersive->isChecked());
    QVERIFY(window.isFullScreen());
    QVERIFY(IsTopBarShown(window));
    QVERIFY(window.IsPreviewMode());

    // Between the modes of pages, kept.
    QTest::keyClick(Preview(window), Qt::Key_F11, Qt::ShiftModifier);
    QVERIFY(immersive->isChecked());
    Action(window, "action_global_toggle_reading_mode")->trigger();
    QTRY_VERIFY(window.IsReadingMode());
    QVERIFY(immersive->isChecked());
    QVERIFY(!ToolBar(window)->isVisible());
}

void TestMainWindow::immersiveMode_leftByF11FromFullScreen_fullScreenChecked()
{
    // F11, Shift+F11, F11: full screen still, as it was before (設計重點
    // 11.2), but the action of F11 unchecked itself, the window state not
    // changing to check it again (R2-B15). Its check is the window's.
    const QString album = Data(QStringLiteral("畫冊"));
    CreateImages(album, {QStringLiteral("001.png")});
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    EnterPreviewIn(window, album, 0);
    QAction* full_screen = Action(window, "action_global_toggle_fullscreen");
    QAction* immersive = Action(window, "action_global_toggle_immersive_mode");
    QTest::keyClick(Preview(window), Qt::Key_F11);
    QTRY_VERIFY(window.isFullScreen());
    QVERIFY(full_screen->isChecked());
    QTest::keyClick(Preview(window), Qt::Key_F11, Qt::ShiftModifier);
    QVERIFY(immersive->isChecked());
    QTest::keyClick(Preview(window), Qt::Key_F11);
    QVERIFY(!immersive->isChecked());
    QCoreApplication::processEvents();  // a change of the window state comes queued
    QVERIFY(window.isFullScreen());
    QVERIFY(full_screen->isChecked());
    QTest::keyClick(Preview(window), Qt::Key_F11);  // out of full screen, as checked
    QTRY_VERIFY(!window.isFullScreen());
    QVERIFY(!full_screen->isChecked());
}

void TestMainWindow::immersiveMode_thumbnailMode_fullScreenItsBarsShownKeptAcrossTheModes()
{
    // 設計重點 11.3 (M28.5-17): entered in the thumbnail mode too, which is
    // full screen there, its bars shown as always; kept between the modes,
    // those of pages hiding every bar again; Esc and F11 leave it there too,
    // back to the window before it.
    const QString album = Data(QStringLiteral("畫冊"));
    CreateImages(album, {QStringLiteral("001.png"), QStringLiteral("002.png")});
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    NavigateAndWait(window, album);
    ShowWithFocusInList(window);
    QAction* immersive = Action(window, "action_global_toggle_immersive_mode");
    QVERIFY(immersive->isEnabled());
    QTest::keyClick(List(window), Qt::Key_F11, Qt::ShiftModifier);
    QVERIFY(immersive->isChecked());
    QTRY_VERIFY(window.isFullScreen());
    QVERIFY(IsTopBarShown(window));
    QVERIFY(window.statusBar()->isVisible());
    QVERIFY(IconBarOf(window)->isVisible());

    // Opened: every bar hidden; back: shown again, in it still.
    EnterPreviewIn(window, album, 0);
    QVERIFY(immersive->isChecked());
    QVERIFY(window.isFullScreen());
    QVERIFY(!ToolBar(window)->isVisible());
    QVERIFY(!IsBottomBarShown(window));
    QVERIFY(!IconBarOf(window)->isVisible());
    Action(window, "action_global_toggle_thumbnail_mode")->trigger();
    QVERIFY(!window.IsPreviewMode());
    QVERIFY(immersive->isChecked());
    QVERIFY(window.isFullScreen());
    QVERIFY(IsTopBarShown(window));
    QVERIFY(window.statusBar()->isVisible());
    QVERIFY(IconBarOf(window)->isVisible());
    QTest::keyClick(List(window), Qt::Key_Escape);  // out of it, the window before
    QVERIFY(!immersive->isChecked());
    QTRY_VERIFY(!window.isFullScreen());
    QVERIFY(!window.IsPreviewMode());
    // The platform tells of the window's state later (offscreen: each change
    // queued): told before it changes again, not as if the system had taken
    // the window out of full screen once it is in immersive mode again.
    QCoreApplication::processEvents();

    // From the reading mode the same; F11 leaves it there too.
    QTest::keyClick(List(window), Qt::Key_F11, Qt::ShiftModifier);
    QTRY_VERIFY(window.isFullScreen());
    EnterReadingIn(window, album, 1);
    QVERIFY(immersive->isChecked());
    QVERIFY(!ToolBar(window)->isVisible());
    Action(window, "action_global_toggle_thumbnail_mode")->trigger();
    QVERIFY(!window.IsReadingMode());
    QVERIFY(immersive->isChecked());
    QVERIFY(IsTopBarShown(window));
    QTest::keyClick(List(window), Qt::Key_F11);
    QVERIFY(!immersive->isChecked());
    QTRY_VERIFY(!window.isFullScreen());
    QVERIFY(IsTopBarShown(window));
}

void TestMainWindow::immersiveMode_mouseActionSetToIt_entersIt()
{
    // 設計重點 11.4: a global action, which the mouse tab offers too.
    settings_->SetMouseAction(KeyContext::PreviewMode, MouseInput::DoubleClick,
                              KeyAction::ToggleImmersiveMode);
    MainWindow window(*settings_, paths_);
    EnterPreviewAt(window, 2);
    Preview(window)->SetClickLayout(ClickLayout::None);
    QWidget* page = Preview(window)->viewport();
    const QPoint middle = page->rect().center();
    QTest::mouseDClick(page, Qt::LeftButton, Qt::NoModifier, middle);
    QTest::mouseRelease(page, Qt::LeftButton, Qt::NoModifier, middle);
    QTRY_VERIFY(window.isFullScreen());
    QVERIFY(Action(window, "action_global_toggle_immersive_mode")->isChecked());
    QVERIFY(!ToolBar(window)->isVisible());
}

void TestMainWindow::folderTree_followsTheLocation_expandedSelectedAndSeen()
{
    // docs/milestones/M28.5-left-bar.md, 設計重點 5.6, 6 (工作項目 5): while
    // it shows, the tree goes down to the location, listing each level, and
    // selects it; in the modes of pages, the page's folder. Closed, it lists
    // nothing; opened, it goes there.
    const QString series = Data(QStringLiteral("系列"));
    CreateImages(series + QStringLiteral("/第1卷"), {QStringLiteral("001.png")});
    CreateImages(series + QStringLiteral("/第2卷"), {QStringLiteral("001.png")});
    CreateImages(Data(QStringLiteral("畫冊/風景")), {QStringLiteral("001.png")});
    settings_->SetBarMode(LayoutBar::Left, BarMode::Shown);  // the panel through the modes
    MainWindow window(*settings_, paths_);
    window.resize(900, 600);
    window.SetFolderTreeRoots({{VfsPath{data_->path(), QString()}, QStringLiteral("資料")}});
    FolderTreeModel& model = window.GetFolderTreeModel();
    auto* tree = window.findChild<QTreeView*>(QStringLiteral("folderTree"));
    const auto selected = [&window] {
        return TreeCurrent(window);
    };
    NavigateAndWait(window, series + QStringLiteral("/第1卷"));
    ShowWithFocusInList(window);
    QTest::mouseClick(FolderTreeButton(window), Qt::LeftButton);
    QTRY_COMPARE(selected(), series + QStringLiteral("/第1卷"));
    QVERIFY(tree->isExpanded(model.IndexOf(VfsPath{series, QString()})));
    QVERIFY(tree->isExpanded(tree->currentIndex()));  // the location too, its items listed
    QVERIFY(model.IsListed(tree->currentIndex()));
    QVERIFY(tree->selectionModel()->isSelected(tree->currentIndex()));

    EnterPreviewIn(window, series + QStringLiteral("/第1卷"), 0);
    Action(window, "action_preview_mode_next_folder")->trigger();
    QTRY_COMPARE(selected(), series + QStringLiteral("/第2卷"));

    // Closed: nothing listed; opened, revealed.
    QTest::mouseClick(FolderTreeButton(window), Qt::LeftButton);
    QVERIFY(!PanelOf(window)->isVisible());
    QTest::keyClick(Preview(window), Qt::Key_Escape);  // the thumbnails
    QTRY_VERIFY(!window.IsPreviewMode());
    NavigateAndWait(window, Data(QStringLiteral("畫冊/風景")));
    QVERIFY(!model.IsListed(model.IndexOf(VfsPath{Data(QStringLiteral("畫冊")), QString()})));
    QTest::mouseClick(FolderTreeButton(window), Qt::LeftButton);
    QTRY_COMPARE(selected(), Data(QStringLiteral("畫冊/風景")));
}

void TestMainWindow::folderTree_opened_drawnOnceAtTheLocation()
{
    // M28.5-11 (docs/milestones/M28.5-left-bar.md, 設計重點 5.7): opened, the
    // tree draws its items once it is down at the location, not the roots
    // first (it lists nothing while closed), the loading look meanwhile
    // (M28.5-15); opened again after the location changed meanwhile, not
    // where it was either.
    const QString series = Data(QStringLiteral("系列"));
    CreateImages(series + QStringLiteral("/第1卷"), {QStringLiteral("001.png")});
    CreateImages(Data(QStringLiteral("畫冊/風景")), {QStringLiteral("001.png")});
    MainWindow window(*settings_, paths_);
    window.resize(900, 600);
    window.SetFolderTreeRoots({{VfsPath{data_->path(), QString()}, QStringLiteral("資料")}});
    auto* tree = window.findChild<QTreeView*>(QStringLiteral("folderTree"));
    const auto drawn = [tree] {
        return IsDrawn(tree);
    };
    NavigateAndWait(window, series + QStringLiteral("/第1卷"));
    ShowWithFocusInList(window);
    QTest::mouseClick(FolderTreeButton(window), Qt::LeftButton);
    QVERIFY(!drawn());
    QVERIFY(IsLoadingDrawn(tree));
    QTRY_COMPARE(TreeCurrent(window), series + QStringLiteral("/第1卷"));
    QTRY_VERIFY(drawn());
    QVERIFY(!IsLoadingDrawn(tree));

    QTest::mouseClick(FolderTreeButton(window), Qt::LeftButton);  // closed
    QVERIFY(!PanelOf(window)->isVisible());
    NavigateAndWait(window, Data(QStringLiteral("畫冊/風景")));
    QTest::mouseClick(FolderTreeButton(window), Qt::LeftButton);
    QVERIFY(!drawn());
    QVERIFY(IsLoadingDrawn(tree));
    QTRY_COMPARE(TreeCurrent(window), Data(QStringLiteral("畫冊/風景")));
    QTRY_VERIFY(drawn());
}

void TestMainWindow::folderTree_pinnedOpenAtStart_drawnOnceAtTheLocation()
{
    // M28.5-14 (docs/milestones/M28.5-left-bar.md, 設計重點 5.7): pinned and
    // open when the program was closed, the panel shows as the window is
    // made, no location open yet; the tree draws its items once it is down
    // at the location opened then (the last one, at the start), not the
    // roots and the levels on the way first.
    const QString series = Data(QStringLiteral("系列"));
    CreateImages(series + QStringLiteral("/第1卷"), {QStringLiteral("001.png")});
    settings_->SetLeftPanelPinned(true);
    settings_->SetOpenLeftPanel(LeftPanel::FolderTree);
    MainWindow window(*settings_, paths_);
    window.resize(900, 600);
    window.SetFolderTreeRoots({{VfsPath{data_->path(), QString()}, QStringLiteral("資料")}});
    auto* tree = window.findChild<FolderTreeView*>(QStringLiteral("folderTree"));
    QVERIFY(PanelOf(window)->isVisibleTo(&window));
    // As main.cpp: the location opened, then the window shown.
    window.OpenPaths({series + QStringLiteral("/第1卷")});
    QVERIFY(tree->IsPaintHeld());
    ShowWithFocusInList(window);
    QTRY_COMPARE(TreeCurrent(window), series + QStringLiteral("/第1卷"));
    QTRY_VERIFY(!tree->IsPaintHeld());
    QVERIFY(IsDrawn(tree));
}

void TestMainWindow::folderTree_shownBeforeALocation_followsItInSight()
{
    // M28.5-14 (設計重點 5.7; code review): the panel shown with no location
    // open, its drives drawn (pinned and open at the start, none opened then):
    // a location opened later, the tree goes there in sight, as while it
    // shows; not blank meanwhile.
    const QString series = Data(QStringLiteral("系列"));
    CreateImages(series + QStringLiteral("/第1卷"), {QStringLiteral("001.png")});
    settings_->SetLeftPanelPinned(true);
    settings_->SetOpenLeftPanel(LeftPanel::FolderTree);
    MainWindow window(*settings_, paths_);
    window.resize(900, 600);
    window.SetFolderTreeRoots({{VfsPath{data_->path(), QString()}, QStringLiteral("資料")}});
    auto* tree = window.findChild<FolderTreeView*>(QStringLiteral("folderTree"));
    ShowWithFocusInList(window);
    QTRY_VERIFY(IsDrawn(tree));
    window.OpenPaths({series + QStringLiteral("/第1卷")});
    QVERIFY(!tree->IsPaintHeld());
    QTRY_COMPARE(TreeCurrent(window), series + QStringLiteral("/第1卷"));
}

void TestMainWindow::folderPanel_title_theLocationsNameItsPathInTheTooltip()
{
    // M28.5-12 (docs/milestones/M28.5-left-bar.md, 設計重點 8.1, 3.5): the
    // panel's title is the location's name, its whole path in the tooltip,
    // then what clicking it does (M28.5-16); in an archive, the archive's
    // name; none open, the panel's own. The
    // panel as wide by default whatever the name, also a short one after a
    // long one shown (code review: the title's row, a layout in another, kept
    // the long one's width while the panel was closed).
    const QString name = QString(2 * FolderTreeView::kMostNameChars, QChar(0x4E00));
    CreateImages(Data(name), {QStringLiteral("001.png")});
    const QString zip = Data(QStringLiteral("第1卷.zip"));
    CreateZip(zip, {test::ZipEntry{.name = "001.png", .data = "1"}});
    MainWindow window(*settings_, paths_);
    window.resize(900, 600);
    auto* title = window.findChild<ElidedLabel*>(QStringLiteral("leftPanelTitle"));
    QCOMPARE(title->GetFullText(), QStringLiteral("Folders"));
    ShowWithFocusInList(window);
    QTest::mouseClick(FolderTreeButton(window), Qt::LeftButton);
    QVERIFY(PanelOf(window)->isVisible());
    const int width = PanelOf(window)->width();
    QTest::mouseClick(FolderTreeButton(window), Qt::LeftButton);

    NavigateAndWait(window, Data(name));
    QCOMPARE(title->GetFullText(), name);
    QCOMPARE(title->toolTip(), QDir::toNativeSeparators(Data(name)) +
                                   QStringLiteral("\nClick to reveal it in the tree"));
    QTest::mouseClick(FolderTreeButton(window), Qt::LeftButton);
    QVERIFY(PanelOf(window)->isVisible());
    QCOMPARE(PanelOf(window)->width(), width);
    QTest::mouseClick(FolderTreeButton(window), Qt::LeftButton);

    NavigateAndWait(window, zip);
    QCOMPARE(title->GetFullText(), QStringLiteral("第1卷.zip"));
    QCOMPARE(title->toolTip(),
             QDir::toNativeSeparators(zip) + QStringLiteral("\nClick to reveal it in the tree"));
    QTest::mouseClick(FolderTreeButton(window), Qt::LeftButton);
    QVERIFY(PanelOf(window)->isVisible());
    QCOMPARE(PanelOf(window)->width(), width);
}

void TestMainWindow::folderTree_locationInAHiddenFolder_listedThroughItWhileThere()
{
    // docs/milestones/M28.5-left-bar.md, 設計重點 4.2 (M28.5-05): the
    // location under a hidden folder (as AppData is): the tree goes down
    // through it, listed and faint while the location is in it, the folders
    // under it listed as anywhere; elsewhere, gone; back there, looked for
    // again in its folder, listed before.
    const QString hidden = MakeHiddenFolder(data_->path());
    const QString series = hidden + QStringLiteral("/系列");
    CreateImages(series + QStringLiteral("/第1卷"), {QStringLiteral("001.png")});
    CreateImages(series + QStringLiteral("/第2卷"), {QStringLiteral("001.png")});
    CreateImages(Data(QStringLiteral("畫冊")), {QStringLiteral("001.png")});
    settings_->SetBarMode(LayoutBar::Left, BarMode::Shown);
    MainWindow window(*settings_, paths_);
    window.resize(900, 600);
    window.SetFolderTreeRoots({{VfsPath{data_->path(), QString()}, QStringLiteral("資料")}});
    FolderTreeModel& model = window.GetFolderTreeModel();
    NavigateAndWait(window, series + QStringLiteral("/第1卷"));
    ShowWithFocusInList(window);
    QTest::mouseClick(FolderTreeButton(window), Qt::LeftButton);
    QTRY_COMPARE(TreeCurrent(window), series + QStringLiteral("/第1卷"));
    QVERIFY(IsFaint(model.IndexOf(VfsPath{hidden, QString()})));
    const QModelIndex series_item = model.IndexOf(VfsPath{series, QString()});
    QVERIFY(series_item.isValid());
    QVERIFY(!IsFaint(series_item));
    QCOMPARE(model.rowCount(series_item), 2);

    NavigateAndWait(window, Data(QStringLiteral("畫冊")));
    QTRY_COMPARE(TreeCurrent(window), Data(QStringLiteral("畫冊")));
    QVERIFY(!model.IndexOf(VfsPath{hidden, QString()}).isValid());

    NavigateAndWait(window, series + QStringLiteral("/第2卷"));
    QTRY_COMPARE(TreeCurrent(window), series + QStringLiteral("/第2卷"));
    QVERIFY(IsFaint(model.IndexOf(VfsPath{hidden, QString()})));
}

void TestMainWindow::folderTree_doubleClick_thumbnailModeOpensAsAThumbnailsFolder()
{
    // 設計重點 7.1, 7.4 (待確認問題 4 的 B; M28.5-04): double-clicked in the
    // thumbnail mode, as a folder of the thumbnails opened: its first image
    // in the mode set (the preview mode by default), or its items when it
    // has no images; the location's own item does nothing, and is not
    // collapsed; the panel stays, the keys back in the view.
    const QString series = Data(QStringLiteral("系列"));
    CreateImages(series + QStringLiteral("/第1卷"),
                 {QStringLiteral("001.png"), QStringLiteral("002.png")});
    CreateImages(series + QStringLiteral("/目錄/子集"), {QStringLiteral("001.png")});
    settings_->SetBarMode(LayoutBar::Left, BarMode::Shown);
    settings_->SetOpenFolderMode(ViewMode::Preview);  // the default (init() sets the thumbnails)
    MainWindow window(*settings_, paths_);
    window.resize(900, 600);
    window.SetFolderTreeRoots({{VfsPath{data_->path(), QString()}, QStringLiteral("資料")}});
    FolderTreeModel& model = window.GetFolderTreeModel();
    auto* tree = window.findChild<QTreeView*>(QStringLiteral("folderTree"));
    NavigateAndWait(window, series);
    ShowWithFocusInList(window);
    QTest::mouseClick(FolderTreeButton(window), Qt::LeftButton);
    Action(window, "actionPinPanel")->trigger();  // stays open through the modes
    QTRY_VERIFY(model.IndexOf(VfsPath{series + QStringLiteral("/第1卷"), QString()}).isValid());
    const auto double_click = [tree, &model](const QString& host) {
        const QModelIndex index = model.IndexOf(VfsPath{host, QString()});
        QVERIFY(index.isValid());
        tree->scrollTo(index);
        // A click, the double click (all that QTest::mouseDClick() sends)
        // and a release.
        const QPoint at = tree->visualRect(index).center();
        QTest::mouseClick(tree->viewport(), Qt::LeftButton, Qt::NoModifier, at);
        QTest::mouseDClick(tree->viewport(), Qt::LeftButton, Qt::NoModifier, at);
        QTest::mouseRelease(tree->viewport(), Qt::LeftButton, Qt::NoModifier, at);
    };
    double_click(series);  // the location: nothing
    QVERIFY(!window.IsPreviewMode());
    QCOMPARE(window.GetNavigator().GetLocation().host, series);
    QVERIFY(tree->isExpanded(model.IndexOf(VfsPath{series, QString()})));

    QSignalSpy shown(Preview(window), &PreviewPanel::PageShown);
    double_click(series + QStringLiteral("/第1卷"));
    QTRY_COMPARE(window.GetNavigator().GetLocation().host, series + QStringLiteral("/第1卷"));
    QTRY_VERIFY(window.IsPreviewMode());
    QVERIFY(shown.count() > 0 || shown.wait());
    QCOMPARE(Preview(window)->GetPagePath().host, series + QStringLiteral("/第1卷/001.png"));
    QVERIFY(Preview(window)->hasFocus());
    QVERIFY(PanelOf(window)->isVisible());

    Action(window, "action_global_toggle_thumbnail_mode")->trigger();
    QTRY_VERIFY(!window.IsPreviewMode());
    double_click(series + QStringLiteral("/目錄"));  // no images: its items
    QTRY_COMPARE(window.GetNavigator().GetLocation().host, series + QStringLiteral("/目錄"));
    QVERIFY(!window.IsPreviewMode() && !window.IsReadingMode());
    QVERIFY(List(window)->hasFocus());
}

void TestMainWindow::folderTree_doubleClick_modesOfPagesGoThereTheirWay()
{
    // 設計重點 7.2～7.4 (M28.5-04): double-clicked in the preview mode, its
    // first image; in the reading mode, its first page; no images, the
    // thumbnails and why; the location's own item keeps the page where it is.
    const QString series = Data(QStringLiteral("系列"));
    CreateImages(series + QStringLiteral("/第1卷"),
                 {QStringLiteral("001.png"), QStringLiteral("002.png")});
    CreateImages(series + QStringLiteral("/第2卷"),
                 {QStringLiteral("001.png"), QStringLiteral("002.png")});
    QVERIFY(QDir().mkpath(series + QStringLiteral("/空的")));
    settings_->SetBarMode(LayoutBar::Left, BarMode::Shown);
    settings_->SetLeftPanelPinned(true);
    MainWindow window(*settings_, paths_);
    window.resize(900, 600);
    window.SetFolderTreeRoots({{VfsPath{data_->path(), QString()}, QStringLiteral("資料")}});
    FolderTreeModel& model = window.GetFolderTreeModel();
    auto* tree = window.findChild<QTreeView*>(QStringLiteral("folderTree"));
    EnterPreviewIn(window, series + QStringLiteral("/第1卷"), 1);
    QTest::mouseClick(FolderTreeButton(window), Qt::LeftButton);
    QTRY_VERIFY(model.IndexOf(VfsPath{series + QStringLiteral("/第2卷"), QString()}).isValid());
    const auto double_click = [tree, &model](const QString& host) {
        const QModelIndex index = model.IndexOf(VfsPath{host, QString()});
        QVERIFY(index.isValid());
        tree->scrollTo(index);
        // A click, the double click (all that QTest::mouseDClick() sends)
        // and a release.
        const QPoint at = tree->visualRect(index).center();
        QTest::mouseClick(tree->viewport(), Qt::LeftButton, Qt::NoModifier, at);
        QTest::mouseDClick(tree->viewport(), Qt::LeftButton, Qt::NoModifier, at);
        QTest::mouseRelease(tree->viewport(), Qt::LeftButton, Qt::NoModifier, at);
    };
    double_click(series + QStringLiteral("/第1卷"));  // the location: the page stays
    QCOMPARE(Preview(window)->GetPageIndex(), 1);
    double_click(series + QStringLiteral("/第2卷"));
    QTRY_COMPARE(window.GetNavigator().GetLocation().host, series + QStringLiteral("/第2卷"));
    QTRY_COMPARE(Preview(window)->GetPagePath().host, series + QStringLiteral("/第2卷/001.png"));
    QVERIFY(window.IsPreviewMode());

    Action(window, "action_global_toggle_reading_mode")->trigger();
    QTRY_VERIFY(window.IsReadingMode());
    double_click(series + QStringLiteral("/第1卷"));
    QTRY_COMPARE(window.GetNavigator().GetLocation().host, series + QStringLiteral("/第1卷"));
    QVERIFY(window.IsReadingMode());
    QTRY_COMPARE(Reading(window)->GetCurrentPath().host, series + QStringLiteral("/第1卷/001.png"));

    double_click(series + QStringLiteral("/空的"));
    QTRY_VERIFY(!window.IsPreviewMode() && !window.IsReadingMode());
    QTRY_VERIFY(Toasts(window).contains(QStringLiteral("There are no images in this folder")));
}

void TestMainWindow::folderTree_click_selectsOnlyTheKeysInTheTree()
{
    // 設計重點 3.10, 7.4 (M28.5-04): a click selects the item only, as ↑↓
    // do: nothing opened, the page where it was, the keys in the tree;
    // Enter opens it then.
    const QString series = Data(QStringLiteral("系列"));
    CreateImages(series + QStringLiteral("/第1卷"),
                 {QStringLiteral("001.png"), QStringLiteral("002.png")});
    CreateImages(series + QStringLiteral("/第2卷"), {QStringLiteral("001.png")});
    settings_->SetBarMode(LayoutBar::Left, BarMode::Shown);
    settings_->SetLeftPanelPinned(true);
    MainWindow window(*settings_, paths_);
    window.resize(900, 600);
    window.SetFolderTreeRoots({{VfsPath{data_->path(), QString()}, QStringLiteral("資料")}});
    FolderTreeModel& model = window.GetFolderTreeModel();
    auto* tree = window.findChild<QTreeView*>(QStringLiteral("folderTree"));
    EnterPreviewIn(window, series + QStringLiteral("/第1卷"), 1);
    QTest::mouseClick(FolderTreeButton(window), Qt::LeftButton);
    QTRY_VERIFY(model.IndexOf(VfsPath{series + QStringLiteral("/第2卷"), QString()}).isValid());
    QTRY_VERIFY(IsTreeDrawn(window));
    const QModelIndex volume = model.IndexOf(VfsPath{series + QStringLiteral("/第2卷"), QString()});
    tree->scrollTo(volume);
    QSignalSpy changed(&window.GetNavigator(), &ContentNavigator::LocationChanged);

    QTest::mouseClick(tree->viewport(), Qt::LeftButton, Qt::NoModifier,
                      tree->visualRect(volume).center());
    QCOMPARE(TreeCurrent(window), series + QStringLiteral("/第2卷"));
    QCOMPARE(changed.count(), 0);
    QCOMPARE(window.GetNavigator().GetLocation().host, series + QStringLiteral("/第1卷"));
    QVERIFY(window.IsPreviewMode());
    QCOMPARE(Preview(window)->GetPageIndex(), 1);
    QVERIFY(tree->hasFocus());

    QTest::keyClick(tree, Qt::Key_Return);
    QCOMPARE(changed.count(), 1);
    QCOMPARE(window.GetNavigator().GetLocation().host, series + QStringLiteral("/第2卷"));
    QTRY_COMPARE(Preview(window)->GetPagePath().host, series + QStringLiteral("/第2卷/001.png"));
}

void TestMainWindow::folderTree_keys_moveWithoutOpeningEnterOpens()
{
    // 設計重點 3.10, 7.5: opened from the keys or the menu (not its button),
    // the keys go to the tree: the arrows move and expand whatever keys the
    // modes' actions have (the page not turned), Enter opens.
    const QString series = Data(QStringLiteral("系列"));
    CreateImages(series + QStringLiteral("/第1卷"), {QStringLiteral("001.png")});
    CreateImages(series + QStringLiteral("/第2卷"), {QStringLiteral("001.png")});
    settings_->SetOpenFolderMode(ViewMode::Thumbnail);
    MainWindow window(*settings_, paths_);
    window.resize(900, 600);
    window.SetFolderTreeRoots({{VfsPath{data_->path(), QString()}, QStringLiteral("資料")}});
    auto* tree = window.findChild<QTreeView*>(QStringLiteral("folderTree"));
    NavigateAndWait(window, series + QStringLiteral("/第1卷"));
    ShowWithFocusInList(window);
    Action(window, "action_global_toggle_folder_tree")->trigger();  // as the menu does
    QVERIFY(tree->hasFocus());
    QTRY_COMPARE(TreeCurrent(window), series + QStringLiteral("/第1卷"));
    QTRY_VERIFY(IsTreeDrawn(window));
    // Down: the next volume (the first has no folders), not opened.
    QTest::keyClick(tree, Qt::Key_Down);
    QCOMPARE(TreeCurrent(window), series + QStringLiteral("/第2卷"));
    QCOMPARE(window.GetNavigator().GetLocation().host, series + QStringLiteral("/第1卷"));
    QSignalSpy changed(&window.GetNavigator(), &ContentNavigator::LocationChanged);
    QSignalSpy ready(&window.GetNavigator(), &ContentNavigator::ItemsReady);
    QTest::keyClick(tree, Qt::Key_Return);
    QCOMPARE(changed.count(), 1);
    QCOMPARE(window.GetNavigator().GetLocation().host, series + QStringLiteral("/第2卷"));
    QVERIFY(tree->hasFocus());  // opened from the keys: they stay
    QVERIFY(ready.wait());

    // In the preview mode, the arrows are the tree's.
    settings_->SetBarMode(LayoutBar::Left, BarMode::Shown);
    settings_->SetLeftPanelPinned(true);
    window.ApplySettings();
    List(window)->setFocus();  // the thumbnails' keys, to open the page
    EnterPreviewIn(window, series + QStringLiteral("/第2卷"), 0);
    if (!FolderTreeButton(window)->isChecked()) {
        Action(window, "action_global_toggle_folder_tree")->trigger();
    }
    tree->setFocus();
    QTRY_COMPARE(TreeCurrent(window), series + QStringLiteral("/第2卷"));
    QTest::keyClick(tree, Qt::Key_Up);
    QCOMPARE(TreeCurrent(window), series + QStringLiteral("/第1卷"));
    QVERIFY(window.IsPreviewMode());
    QCOMPARE(window.GetNavigator().GetLocation().host, series + QStringLiteral("/第2卷"));
}

// docs/milestones/M29.5-tree-jump-redo.md, 設計重點 2.1 (M28.5-13): Ctrl+F
// with the keys in the tree, its find bar under the panel's title, the keys
// in it; again there, its text selected; Esc closes it, the keys back in
// the tree, the panel open still (not pinned: Esc would close it). In the
// thumbnails, their search as before.
void TestMainWindow::folderTree_ctrlF_inTheTreeItsFindBarInTheThumbnailsTheirSearch()
{
    const QString series = Data(QStringLiteral("series"));
    CreateImages(series + QStringLiteral("/vol1"), {QStringLiteral("001.png")});
    CreateImages(series + QStringLiteral("/vol2"), {QStringLiteral("001.png")});
    settings_->SetOpenFolderMode(ViewMode::Thumbnail);
    MainWindow window(*settings_, paths_);
    window.resize(900, 600);
    window.SetFolderTreeRoots({{VfsPath{data_->path(), QString()}, QStringLiteral("Data")}});
    auto* tree = window.findChild<QTreeView*>(QStringLiteral("folderTree"));
    auto* find_bar = window.findChild<TreeFindBar*>(QStringLiteral("treeFindBar"));
    QVERIFY(find_bar != nullptr);
    NavigateAndWait(window, series + QStringLiteral("/vol1"));
    ShowWithFocusInList(window);
    Action(window, "action_global_toggle_folder_tree")->trigger();
    QVERIFY(tree->hasFocus());
    QTRY_VERIFY(IsTreeDrawn(window));
    QVERIFY(!find_bar->isVisible());

    QTest::keyClick(tree, Qt::Key_F, Qt::ControlModifier);
    QVERIFY(find_bar->isVisible());
    QVERIFY(find_bar->GetField()->hasFocus());
    QVERIFY(PanelOf(window)->isAncestorOf(find_bar));
    QVERIFY(find_bar->geometry().bottom() < tree->geometry().top());  // over the tree
    QVERIFY(!window.findChild<SearchBar*>()->isVisible());
    find_bar->GetField()->setText(QStringLiteral("vol"));
    find_bar->GetField()->deselect();
    QTest::keyClick(find_bar->GetField(), Qt::Key_F, Qt::ControlModifier);
    QCOMPARE(find_bar->GetField()->selectedText(), QStringLiteral("vol"));

    QTest::keyClick(find_bar->GetField(), Qt::Key_Escape);
    QVERIFY(!find_bar->isVisible());
    QVERIFY(tree->hasFocus());
    QVERIFY(PanelOf(window)->isVisible());

    List(window)->setFocus();
    QTest::keyClick(List(window), Qt::Key_F, Qt::ControlModifier);
    QVERIFY(window.findChild<SearchBar*>()->isVisible());
    QVERIFY(!find_bar->isVisible());
}

void TestMainWindow::folderTree_findTyped_foundFromTheTopWithoutAHint()
{
    // R3-U41 (M31.5): typing, a folder found from the top again (above the
    // one selected) showed the hint, as Enter does: it is Enter's and F3's
    // (docs/milestones/M29.5-tree-jump-redo.md, 設計重點 2.3).
    const QString series = Data(QStringLiteral("series"));
    for (const char* name : {"bonus", "vol1", "vol2"}) {
        CreateImages(series + u'/' + QLatin1String(name), {QStringLiteral("001.png")});
    }
    settings_->SetOpenFolderMode(ViewMode::Thumbnail);
    MainWindow window(*settings_, paths_);
    window.resize(900, 600);
    window.SetFolderTreeRoots({{VfsPath{data_->path(), QString()}, QStringLiteral("Data")}});
    auto* tree = window.findChild<QTreeView*>(QStringLiteral("folderTree"));
    auto* find_bar = window.findChild<TreeFindBar*>(QStringLiteral("treeFindBar"));
    NavigateAndWait(window, series);
    ShowWithFocusInList(window);
    Action(window, "action_global_toggle_folder_tree")->trigger();
    QTRY_COMPARE(TreeCurrent(window), series);
    QTRY_VERIFY(window.GetFolderTreeModel()
                    .IndexOf(VfsPath{series + QStringLiteral("/vol2"), QString()})
                    .isValid());
    QTRY_VERIFY(IsTreeDrawn(window));
    QTest::keyClick(tree, Qt::Key_F, Qt::ControlModifier);
    QLineEdit* field = find_bar->GetField();
    QTest::keyClicks(field, QStringLiteral("vol2"));
    QCOMPARE(TreeCurrent(window), series + QStringLiteral("/vol2"));
    field->selectAll();
    QTest::keyClicks(field, QStringLiteral("bon"));
    QCOMPARE(TreeCurrent(window), series + QStringLiteral("/bonus"));
    QVERIFY(Toasts(window).isEmpty());
}

void TestMainWindow::leftPanel_themeChanged_shadowInTheNewThemesColour()
{
    // AP (M31.5): the shadow beside the panel over the page kept the colour
    // of the theme it was laid out in (darker in the dark theme) until the
    // next layout.
    const auto restore = qScopeGuard([] { ApplyTheme(ThemePreference::Dark); });
    ApplyTheme(ThemePreference::Dark);
    settings_->SetOpenFolderMode(ViewMode::Thumbnail);
    MainWindow window(*settings_, paths_);
    window.resize(900, 600);
    NavigateAndWait(window, Data(QStringLiteral("作品A")));
    ShowWithFocusInList(window);
    Action(window, "action_global_toggle_folder_tree")->trigger();
    auto* shadow = window.findChild<QWidget*>(QStringLiteral("leftPanelShadow"));
    QTRY_VERIFY(shadow->isVisible());
    const auto edge = [shadow] {
        return shadow->grab().toImage().pixelColor(0, shadow->height() / 2);
    };
    const QColor dark = edge();
    ApplyTheme(ThemePreference::Light);
    QTRY_VERIFY2(edge() != dark, qPrintable(edge().name(QColor::HexArgb)));
}

void TestMainWindow::folderTree_find_typedSelectsAMatchEnterTheNextNothingOpened()
{
    // 設計重點 2.2～2.5: typed, a folder seen whose name holds it selected,
    // not opened; Enter the next one, from the top again past the last (a
    // hint says so), Shift+Enter and Up the one before; none matching, the
    // field framed, the selection where it was. The keys of the file
    // operations edit the text (F2 renames nothing). Esc, then Enter in the
    // tree opens the one found.
    const QString series = Data(QStringLiteral("series"));
    for (const char* name : {"bonus", "vol1", "vol2"}) {
        CreateImages(series + u'/' + QLatin1String(name), {QStringLiteral("001.png")});
    }
    settings_->SetOpenFolderMode(ViewMode::Thumbnail);
    MainWindow window(*settings_, paths_);
    window.resize(900, 600);
    window.SetFolderTreeRoots({{VfsPath{data_->path(), QString()}, QStringLiteral("Data")}});
    auto* tree = window.findChild<QTreeView*>(QStringLiteral("folderTree"));
    auto* find_bar = window.findChild<TreeFindBar*>(QStringLiteral("treeFindBar"));
    NavigateAndWait(window, series);
    ShowWithFocusInList(window);
    Action(window, "action_global_toggle_folder_tree")->trigger();
    QTRY_COMPARE(TreeCurrent(window), series);
    QTRY_VERIFY(window.GetFolderTreeModel()
                    .IndexOf(VfsPath{series + QStringLiteral("/vol2"), QString()})
                    .isValid());
    QTRY_VERIFY(IsTreeDrawn(window));
    QSignalSpy changed(&window.GetNavigator(), &ContentNavigator::LocationChanged);
    QTest::keyClick(tree, Qt::Key_F, Qt::ControlModifier);
    QLineEdit* field = find_bar->GetField();

    QTest::keyClicks(field, QStringLiteral("vol"));
    QCOMPARE(TreeCurrent(window), series + QStringLiteral("/vol1"));
    QVERIFY(field->hasFocus());
    QTest::keyClick(field, Qt::Key_Return);
    QCOMPARE(TreeCurrent(window), series + QStringLiteral("/vol2"));
    QVERIFY(Toasts(window).isEmpty());
    QTest::keyClick(field, Qt::Key_Return);
    QCOMPARE(TreeCurrent(window), series + QStringLiteral("/vol1"));
    QCOMPARE(Toasts(window),
             QStringList{QStringLiteral("Reached the last folder, found from the top again")});
    QTest::keyClick(field, Qt::Key_Return, Qt::ShiftModifier);
    QCOMPARE(TreeCurrent(window), series + QStringLiteral("/vol2"));
    QVERIFY(Toasts(window).contains(
        QStringLiteral("Reached the first folder, found from the bottom again")));
    QTest::keyClick(field, Qt::Key_F3, Qt::ShiftModifier);
    QCOMPARE(TreeCurrent(window), series + QStringLiteral("/vol1"));

    QTest::keyClicks(field, QStringLiteral("zzz"));
    QVERIFY(find_bar->IsNoMatch());
    QCOMPARE(TreeCurrent(window), series + QStringLiteral("/vol1"));
    QTest::keyClick(field, Qt::Key_Return);
    QCOMPARE(TreeCurrent(window), series + QStringLiteral("/vol1"));
    QTest::keyClick(field, Qt::Key_F2);
    QVERIFY(field->hasFocus());
    QVERIFY(tree->findChildren<QLineEdit*>().isEmpty());  // no name edited
    QCOMPARE(changed.count(), 0);
    QCOMPARE(window.GetNavigator().GetLocation().host, series);

    QTest::keyClick(field, Qt::Key_Escape);
    QVERIFY(tree->hasFocus());
    QCOMPARE(TreeCurrent(window), series + QStringLiteral("/vol1"));
    QTest::keyClick(tree, Qt::Key_Return);
    QCOMPARE(window.GetNavigator().GetLocation().host, series + QStringLiteral("/vol1"));
}

void TestMainWindow::folderTree_find_countAndPartsFollowTheTree()
{
    // docs/milestones/M29.5-tree-jump-redo.md, M29.5-03: the bar counts the
    // folders seen that match and which is selected; the tree shows the
    // parts matched; both follow the tree, and go with the bar.
    const QString series = Data(QStringLiteral("series"));
    for (const char* name : {"bonus", "vol1", "vol2"}) {
        CreateImages(series + u'/' + QLatin1String(name), {QStringLiteral("001.png")});
    }
    settings_->SetOpenFolderMode(ViewMode::Thumbnail);
    MainWindow window(*settings_, paths_);
    window.resize(900, 600);
    window.SetFolderTreeRoots({{VfsPath{data_->path(), QString()}, QStringLiteral("Data")}});
    auto* tree = window.findChild<FolderTreeView*>(QStringLiteral("folderTree"));
    auto* find_bar = window.findChild<TreeFindBar*>(QStringLiteral("treeFindBar"));
    NavigateAndWait(window, series);
    ShowWithFocusInList(window);
    Action(window, "action_global_toggle_folder_tree")->trigger();
    QTRY_COMPARE(TreeCurrent(window), series);
    const FolderTreeModel& model = window.GetFolderTreeModel();
    QTRY_VERIFY(model.IndexOf(VfsPath{series + QStringLiteral("/vol2"), QString()}).isValid());
    QTRY_VERIFY(IsTreeDrawn(window));
    QTest::keyClick(tree, Qt::Key_F, Qt::ControlModifier);
    QLineEdit* field = find_bar->GetField();
    QTest::keyClicks(field, QStringLiteral("vol"));
    QCOMPARE(find_bar->GetCountText(), QStringLiteral("1/2"));
    QVERIFY(!tree->GetFindHighlight().IsEmpty());
    QTest::keyClick(field, Qt::Key_Return);
    QCOMPARE(find_bar->GetCountText(), QStringLiteral("2/2"));
    // Another selected in the tree: none of them.
    tree->setCurrentIndex(model.IndexOf(VfsPath{series + QStringLiteral("/bonus"), QString()}));
    QTRY_COMPARE(find_bar->GetCountText(), QStringLiteral("-/2"));
    // Their level collapsed: not seen, none counted.
    tree->collapse(model.IndexOf(VfsPath{series, QString()}));
    QTRY_COMPARE(find_bar->GetCountText(), QStringLiteral("0/0"));
    tree->expand(model.IndexOf(VfsPath{series, QString()}));
    QTRY_COMPARE(find_bar->GetCountText(), QStringLiteral("-/2"));
    QTest::keyClick(field, Qt::Key_Escape);
    QVERIFY(tree->GetFindHighlight().IsEmpty());
    QCOMPARE(find_bar->GetCountText(), QString());
}

void TestMainWindow::folderTree_find_historyItsOwnKeptForTheNextTime()
{
    // docs/milestones/M29.5-tree-jump-redo.md, M29.5-07: the texts found in
    // the tree kept in its own history (not the thumbnails'), written when
    // the program closes; Up in the find bar the next time.
    const QString series = Data(QStringLiteral("series"));
    for (const char* name : {"bonus", "vol1", "vol2"}) {
        CreateImages(series + u'/' + QLatin1String(name), {QStringLiteral("001.png")});
    }
    settings_->SetOpenFolderMode(ViewMode::Thumbnail);
    const auto open_find = [this, &series](MainWindow& window) {
        window.resize(900, 600);
        window.SetFolderTreeRoots({{VfsPath{data_->path(), QString()}, QStringLiteral("Data")}});
        NavigateAndWait(window, series);
        ShowWithFocusInList(window);
        Action(window, "action_global_toggle_folder_tree")->trigger();
        QTRY_COMPARE(TreeCurrent(window), series);
        QTRY_VERIFY(IsTreeDrawn(window));
        QTest::keyClick(window.findChild<QTreeView*>(QStringLiteral("folderTree")), Qt::Key_F,
                        Qt::ControlModifier);
    };
    const auto field_of = [](MainWindow& window) {
        return window.findChild<TreeFindBar*>(QStringLiteral("treeFindBar"))->GetField();
    };
    {
        MainWindow window(*settings_, paths_);
        open_find(window);
        if (QTest::currentTestFailed()) {
            return;
        }
        QLineEdit* field = field_of(window);
        QTest::keyClicks(field, QStringLiteral("vol"));
        QTest::keyClick(field, Qt::Key_Return);
        QCOMPARE(window.GetTreeFindHistory().GetEntries(), QStringList{QStringLiteral("vol")});
        QVERIFY(window.GetSearchHistory().GetEntries().isEmpty());  // the thumbnails' apart
    }
    QVERIFY(QFileInfo::exists(
        QDir(paths_.GetDataDir()).filePath(QStringLiteral("tree_find_history.json"))));
    MainWindow window(*settings_, paths_);
    open_find(window);
    if (QTest::currentTestFailed()) {
        return;
    }
    QLineEdit* field = field_of(window);
    QTest::keyClick(field, Qt::Key_Up);
    QCOMPARE(field->text(), QStringLiteral("vol"));
    QCOMPARE(TreeCurrent(window), series + QStringLiteral("/vol1"));  // found as typed
}

void TestMainWindow::folderTree_find_panelClosed_theBarClosedWithIt()
{
    // Closed with the panel, its text cleared: opened again, the tree as
    // ever.
    const QString series = Data(QStringLiteral("series"));
    CreateImages(series + QStringLiteral("/vol1"), {QStringLiteral("001.png")});
    settings_->SetOpenFolderMode(ViewMode::Thumbnail);
    MainWindow window(*settings_, paths_);
    window.resize(900, 600);
    window.SetFolderTreeRoots({{VfsPath{data_->path(), QString()}, QStringLiteral("Data")}});
    auto* tree = window.findChild<QTreeView*>(QStringLiteral("folderTree"));
    auto* find_bar = window.findChild<TreeFindBar*>(QStringLiteral("treeFindBar"));
    NavigateAndWait(window, series);
    ShowWithFocusInList(window);
    Action(window, "action_global_toggle_folder_tree")->trigger();
    QTRY_VERIFY(IsTreeDrawn(window));
    QTest::keyClick(tree, Qt::Key_F, Qt::ControlModifier);
    QTest::keyClicks(find_bar->GetField(), QStringLiteral("vol"));
    Action(window, "action_global_toggle_folder_tree")->trigger();
    QVERIFY(!PanelOf(window)->isVisible());
    QVERIFY(!find_bar->isVisibleTo(PanelOf(window)));
    QVERIFY(find_bar->GetText().isEmpty());
    Action(window, "action_global_toggle_folder_tree")->trigger();
    QVERIFY(PanelOf(window)->isVisible());
    QVERIFY(!find_bar->isVisible());
    QVERIFY(tree->hasFocus());
}

void TestMainWindow::folderTree_find_narrowPanel_wideEnoughForTheBarWhileOpen()
{
    // Dragged as narrow as it goes (M28.5-16: the pin and "…"), the panel
    // is as wide as the find bar needs while it is open, its buttons all
    // there; closed, as it was.
    const QString series = Data(QStringLiteral("series"));
    CreateImages(series + QStringLiteral("/vol1"), {QStringLiteral("001.png")});
    settings_->SetOpenFolderMode(ViewMode::Thumbnail);
    settings_->SetLeftPanelWidth(1);  // the narrowest
    MainWindow window(*settings_, paths_);
    window.resize(900, 600);
    window.SetFolderTreeRoots({{VfsPath{data_->path(), QString()}, QStringLiteral("Data")}});
    auto* tree = window.findChild<QTreeView*>(QStringLiteral("folderTree"));
    auto* find_bar = window.findChild<TreeFindBar*>(QStringLiteral("treeFindBar"));
    NavigateAndWait(window, series);
    ShowWithFocusInList(window);
    Action(window, "action_global_toggle_folder_tree")->trigger();
    QTRY_VERIFY(IsTreeDrawn(window));
    const int narrow = PanelOf(window)->width();
    QVERIFY(narrow < find_bar->minimumSizeHint().width());
    QTest::keyClick(tree, Qt::Key_F, Qt::ControlModifier);
    QVERIFY(find_bar->width() >= find_bar->minimumSizeHint().width());
    auto* close = find_bar->findChild<QToolButton*>(QStringLiteral("treeFindCloseButton"));
    QVERIFY(find_bar->rect().contains(close->geometry()));
    QTest::keyClick(find_bar->GetField(), Qt::Key_Escape);
    QCOMPARE(PanelOf(window)->width(), narrow);
}

void TestMainWindow::folderTree_find_longCountAtTheNarrowest_panelWidensForIt()
{
    // docs/milestones/M31.5-ui-platform-fixes.md (R3-U42): the panel as narrow
    // as it goes, the find bar on two rows; a count longer than the bar keeps
    // room for ("999/999") widens the panel to show it whole, a shorter one
    // brings it back.
    const QString series = Data(QStringLiteral("series"));
    CreateImages(series + QStringLiteral("/vol1"), {QStringLiteral("001.png")});
    settings_->SetOpenFolderMode(ViewMode::Thumbnail);
    settings_->SetLeftPanelWidth(1);  // the narrowest
    MainWindow window(*settings_, paths_);
    window.resize(900, 600);
    window.SetFolderTreeRoots({{VfsPath{data_->path(), QString()}, QStringLiteral("Data")}});
    auto* tree = window.findChild<QTreeView*>(QStringLiteral("folderTree"));
    auto* find_bar = window.findChild<TreeFindBar*>(QStringLiteral("treeFindBar"));
    NavigateAndWait(window, series);
    ShowWithFocusInList(window);
    Action(window, "action_global_toggle_folder_tree")->trigger();
    QTRY_VERIFY(IsTreeDrawn(window));
    QTest::keyClick(tree, Qt::Key_F, Qt::ControlModifier);
    QVERIFY(find_bar->isVisible());
    QVERIFY(!find_bar->IsOnOneRow());
    find_bar->GetField()->setText(QStringLiteral("vol"));
    QTRY_VERIFY(!find_bar->GetCountText().isEmpty());  // counted by the window
    const int open_width = PanelOf(window)->width();
    find_bar->SetCount(12345, 67890);
    QTRY_VERIFY(PanelOf(window)->width() > open_width);
    QCOMPARE(PanelOf(window)->width(), static_cast<SidePanel*>(PanelOf(window))->GetMinimumWidth());
    auto* under = find_bar->findChild<QLabel*>(QStringLiteral("treeFindCountUnder"));
    QVERIFY(under != nullptr);
    QTRY_VERIFY(under->isVisible());
    QVERIFY(under->width() >= under->sizeHint().width());
    find_bar->SetCount(1, 2);
    QTRY_COMPARE(PanelOf(window)->width(), open_width);
}

void TestMainWindow::folderTree_renameEditor_fileOperationKeysAreItsOwn()
{
    // Code review (M29.5): a name edited in the tree, the keys of the file
    // operations are the editor's, whatever they are (on Linux a field does
    // not take Ctrl+Y as its own: it redid an operation meanwhile).
    settings_->SetKeyboardShortcuts(
        QJsonObject{{QStringLiteral("global"),
                     QJsonObject{{QStringLiteral("redo"), QStringLiteral("Alt+Y")},
                                 {QStringLiteral("undo"), QStringLiteral("Alt+Z")}}}});
    const QString series = Data(QStringLiteral("系列"));
    CreateImages(series + QStringLiteral("/Vol 1"), {QStringLiteral("001.png")});
    CreateImages(series + QStringLiteral("/Vol 2"), {QStringLiteral("001.png")});
    settings_->SetOpenFolderMode(ViewMode::Thumbnail);
    MainWindow window(*settings_, paths_);
    window.resize(900, 600);
    window.SetFolderTreeRoots({{VfsPath{data_->path(), QString()}, QStringLiteral("資料")}});
    FolderTreeModel& model = window.GetFolderTreeModel();
    auto* tree = window.findChild<QTreeView*>(QStringLiteral("folderTree"));
    NavigateAndWait(window, series);
    ShowWithFocusInList(window);
    Action(window, "action_global_toggle_folder_tree")->trigger();
    QTRY_VERIFY(IsTreeDrawn(window));
    const VfsPath volume{series + QStringLiteral("/Vol 2"), QString()};
    QTRY_VERIFY(model.IndexOf(volume).isValid());
    const std::unique_ptr<QMenu> menu(window.CreateFolderTreeMenu(model.IndexOf(volume)));
    menu->findChild<QAction*>(QStringLiteral("actionTreeRename"))->trigger();
    auto* editor = tree->findChild<QLineEdit*>();
    QVERIFY(editor != nullptr);
    for (const Qt::Key key : {Qt::Key_Y, Qt::Key_Z}) {
        QKeyEvent override(QEvent::ShortcutOverride, key, Qt::AltModifier);
        override.ignore();
        QApplication::sendEvent(editor, &override);
        QVERIFY2(override.isAccepted(), qPrintable(QKeySequence(Qt::ALT | key).toString()));
    }
}

void TestMainWindow::folderTree_collapseAllThenLocate_backDownToTheLocation()
{
    // 設計重點 8.4, 8.5 (M28.5-16: the title clicked, the tree's menu):
    // collapsed, only the roots shown; revealed again, down to the location,
    // selected, by clicking the title or from the menu. Without a location,
    // nothing to reveal: the title not to be clicked.
    const QString series = Data(QStringLiteral("系列"));
    CreateImages(series + QStringLiteral("/第1卷"), {QStringLiteral("001.png")});
    MainWindow window(*settings_, paths_);
    window.resize(900, 600);
    window.SetFolderTreeRoots({{VfsPath{data_->path(), QString()}, QStringLiteral("資料")}});
    auto* panel = window.findChild<SidePanel*>(QStringLiteral("leftPanel"));
    QVERIFY(!Action(window, "actionLocate")->isEnabled());
    QVERIFY(Action(window, "actionCollapseAll")->isEnabled());
    QVERIFY(!panel->IsTitleClickable());
    FolderTreeModel& model = window.GetFolderTreeModel();
    auto* tree = window.findChild<QTreeView*>(QStringLiteral("folderTree"));
    NavigateAndWait(window, series + QStringLiteral("/第1卷"));
    QVERIFY(Action(window, "actionLocate")->isEnabled());
    QVERIFY(panel->IsTitleClickable());
    ShowWithFocusInList(window);
    QTest::mouseClick(FolderTreeButton(window), Qt::LeftButton);
    QTRY_COMPARE(TreeCurrent(window), series + QStringLiteral("/第1卷"));
    QTRY_VERIFY(IsTreeDrawn(window));
    const QModelIndex root = model.index(0, 0);
    const QModelIndex holding = model.IndexOf(VfsPath{series, QString()});
    QVERIFY(tree->isExpanded(root));
    Action(window, "actionCollapseAll")->trigger();
    QVERIFY(!tree->isExpanded(root));
    QVERIFY(!tree->isExpanded(holding));
    QSignalSpy clicked(panel, &SidePanel::TitleClicked);
    QTest::mouseClick(window.findChild<QWidget*>(QStringLiteral("leftPanelTitle")), Qt::LeftButton);
    QCOMPARE(clicked.count(), 1);
    QVERIFY(tree->isExpanded(root));
    QVERIFY(tree->isExpanded(holding));
    QCOMPARE(TreeCurrent(window), series + QStringLiteral("/第1卷"));
    QVERIFY(PanelOf(window)->isVisible());  // clicked in it

    Action(window, "actionCollapseAll")->trigger();
    QVERIFY(!tree->isExpanded(root));
    Action(window, "actionLocate")->trigger();
    QVERIFY(tree->isExpanded(root));
    QVERIFY(tree->isExpanded(holding));
    QCOMPARE(TreeCurrent(window), series + QStringLiteral("/第1卷"));
}

void TestMainWindow::folderTree_folderMadeAndRefreshed_theTreeFollows()
{
    // 設計重點 5.5: the location's level is the thumbnails' list: a folder
    // made, refreshed (F5), is in the tree too; the order is the
    // thumbnails'.
    const QString series = Data(QStringLiteral("系列"));
    CreateImages(series + QStringLiteral("/b"), {QStringLiteral("001.png")});
    CreateImages(series + QStringLiteral("/c"), {QStringLiteral("001.png")});
    MainWindow window(*settings_, paths_);
    window.resize(900, 600);
    window.SetFolderTreeRoots({{VfsPath{data_->path(), QString()}, QStringLiteral("資料")}});
    FolderTreeModel& model = window.GetFolderTreeModel();
    NavigateAndWait(window, series);
    ShowWithFocusInList(window);
    QTest::mouseClick(FolderTreeButton(window), Qt::LeftButton);
    QTRY_VERIFY(model.IndexOf(VfsPath{series + QStringLiteral("/b"), QString()}).isValid());
    const auto names = [&model, &series] {
        const QModelIndex parent = model.IndexOf(VfsPath{series, QString()});
        QStringList list;
        for (int row = 0; row < model.rowCount(parent); ++row) {
            list << model.index(row, 0, parent).data().toString();
        }
        return list;
    };
    QCOMPARE(names(), (QStringList{"b", "c"}));
    QVERIFY(QDir().mkpath(series + QStringLiteral("/a")));
    QSignalSpy ready(&window.GetNavigator(), &ContentNavigator::ItemsReady);
    Action(window, "action_global_refresh")->trigger();
    QVERIFY(ready.wait());
    QCOMPARE(names(), (QStringList{"a", "b", "c"}));
    Action(window, "actionSortDescending")->trigger();
    QTRY_COMPARE(names(), (QStringList{"c", "b", "a"}));
}

void TestMainWindow::folderTreeMenu_items_asTheThumbnailsEnabledAsTheyCan()
{
    // docs/milestones/M28.5-left-bar.md, 設計重點 9.1, 9.3 (圖 7): open, show
    // in the file manager; delete, rename; new folder; bookmark, refresh;
    // named as the thumbnails' menu names them (the deletion as set); the
    // tree's own, also alone on its empty space (M28.5-16). A
    // drive is not renamed or deleted, nothing is made in an archive; nor
    // are the location and the folders holding it renamed or deleted
    // (M28.5-18; they were before it, 待確認問題 11 的 B).
    const QString series = Data(QStringLiteral("系列"));
    CreateImages(series + QStringLiteral("/第1卷"), {QStringLiteral("001.png")});
    CreateImages(series + QStringLiteral("/第3卷"), {QStringLiteral("001.png")});
    CreateZip(series + QStringLiteral("/第2卷.zip"),
              {test::ZipEntry{.name = "001.png", .data = "x"}});
    MainWindow window(*settings_, paths_);
    window.resize(900, 600);
    window.SetFolderTreeRoots({{VfsPath{data_->path(), QString()}, QStringLiteral("資料")}});
    FolderTreeModel& model = window.GetFolderTreeModel();
    NavigateAndWait(window, series + QStringLiteral("/第1卷"));
    ShowWithFocusInList(window);
    QTest::mouseClick(FolderTreeButton(window), Qt::LeftButton);
    QTRY_COMPARE(TreeCurrent(window), series + QStringLiteral("/第1卷"));
    const auto menu_of = [&window, &model](const QString& host) {
        return std::unique_ptr<QMenu>(
            window.CreateFolderTreeMenu(model.IndexOf(VfsPath{host, QString()})));
    };
    QTRY_VERIFY(model.IndexOf(VfsPath{series + QStringLiteral("/第3卷"), QString()}).isValid());
    const std::unique_ptr<QMenu> menu = menu_of(series + QStringLiteral("/第3卷"));
    QVERIFY(menu != nullptr);
    QStringList items;
    for (const QAction* action : menu->actions()) {
        items << (action->isSeparator() ? QStringLiteral("|") : action->objectName());
        QVERIFY2(action->isSeparator() || action->isEnabled(), qPrintable(action->objectName()));
    }
    QCOMPARE(items,
             (QStringList{"actionTreeOpen", "actionTreeShowInExplorer", "|", "actionTreeNewFolder",
                          "actionTreeBookmark", "|", "actionTreeRename", "actionTreeDelete", "|",
                          "actionTreeRefresh", "actionLocate", "actionCollapseAll"}));
    QCOMPARE(Action(window, "actionTreeDelete")->text(),
             Action(window, "action_global_move_to_trash")->text());
    QCOMPARE(Action(window, "actionTreeRename")->text(),
             Action(window, "action_global_rename")->text());
    QCOMPARE(Action(window, "actionTreeBookmark")->text(), QStringLiteral("&Add Bookmark…"));
    QCOMPARE(Action(window, "actionLocate")->text(), QStringLiteral("Reveal Current &Location"));
    QCOMPARE(Action(window, "actionCollapseAll")->text(), QStringLiteral("&Collapse All"));

    const std::unique_ptr<QMenu> root = menu_of(data_->path());
    QVERIFY(!root->findChild<QAction*>(QStringLiteral("actionTreeDelete"))->isEnabled());
    QVERIFY(!root->findChild<QAction*>(QStringLiteral("actionTreeRename"))->isEnabled());
    QVERIFY(root->findChild<QAction*>(QStringLiteral("actionTreeNewFolder"))->isEnabled());
    const std::unique_ptr<QMenu> archive = menu_of(series + QStringLiteral("/第2卷.zip"));
    QVERIFY(!archive->findChild<QAction*>(QStringLiteral("actionTreeNewFolder"))->isEnabled());
    QVERIFY(archive->findChild<QAction*>(QStringLiteral("actionTreeDelete"))->isEnabled());
    for (const QString& host : {series + QStringLiteral("/第1卷"), series}) {  // it, holding it
        const std::unique_ptr<QMenu> kept = menu_of(host);
        QVERIFY(!kept->findChild<QAction*>(QStringLiteral("actionTreeDelete"))->isEnabled());
        QVERIFY(!kept->findChild<QAction*>(QStringLiteral("actionTreeRename"))->isEnabled());
        QVERIFY(kept->findChild<QAction*>(QStringLiteral("actionTreeNewFolder"))->isEnabled());
    }
    const std::unique_ptr<QMenu> empty(window.CreateFolderTreeMenu(QModelIndex()));
    QVERIFY(empty != nullptr);
    QStringList its;
    for (const QAction* action : empty->actions()) {
        its << action->objectName();
    }
    QCOMPARE(its, (QStringList{"actionLocate", "actionCollapseAll"}));
}

void TestMainWindow::folderTree_locationAndFoldersHoldingIt_notRenamedOrDeletedAHintInstead()
{
    // 設計重點 9.3 (M28.5-18; renamed and deleted before it, 待確認問題 11
    // 的 B): the location and the folders holding it are not renamed or
    // deleted in the tree: its menu has them disabled, F2 and Delete there
    // tell why, the name not edited and nothing asked. The other folders as
    // before, the location's own items too.
    const QString series = Data(QStringLiteral("系列"));
    CreateImages(series + QStringLiteral("/Vol 1"),
                 {QStringLiteral("001.png"), QStringLiteral("002.png")});
    CreateImages(series + QStringLiteral("/Vol 2"), {QStringLiteral("001.png")});
    settings_->SetBarMode(LayoutBar::Left, BarMode::Shown);
    settings_->SetLeftPanelPinned(true);
    settings_->SetUseTrash(false);  // were it deleted, asked first always
    MainWindow window(*settings_, paths_);
    window.resize(900, 600);
    window.SetFolderTreeRoots({{VfsPath{data_->path(), QString()}, QStringLiteral("資料")}});
    FolderTreeModel& model = window.GetFolderTreeModel();
    auto* tree = window.findChild<QTreeView*>(QStringLiteral("folderTree"));
    EnterPreviewIn(window, series + QStringLiteral("/Vol 1"), 1);
    QTest::mouseClick(FolderTreeButton(window), Qt::LeftButton);
    QTRY_COMPARE(TreeCurrent(window), series + QStringLiteral("/Vol 1"));
    QTRY_VERIFY(IsTreeDrawn(window));
    const auto enabled = [&window, &model](const QString& host, const char* name) {
        const std::unique_ptr<QMenu> menu(
            window.CreateFolderTreeMenu(model.IndexOf(VfsPath{host, QString()})));
        return menu->findChild<QAction*>(QLatin1String(name))->isEnabled();
    };
    for (const QString& host : {series + QStringLiteral("/Vol 1"), series}) {
        QVERIFY2(!enabled(host, "actionTreeRename"), qPrintable(host));
        QVERIFY2(!enabled(host, "actionTreeDelete"), qPrintable(host));
    }
    QVERIFY(enabled(series + QStringLiteral("/Vol 2"), "actionTreeRename"));
    QVERIFY(enabled(series + QStringLiteral("/Vol 2"), "actionTreeDelete"));

    // F2 and Delete with the keys in the tree: why, and nothing else.
    tree->setCurrentIndex(model.IndexOf(VfsPath{series, QString()}));
    tree->setFocus();
    QTest::keyClick(tree, Qt::Key_F2);
    QVERIFY(tree->findChild<QLineEdit*>() == nullptr);
    QVERIFY(Toasts(window).contains(QStringLiteral(
        "Cannot rename: this is the current location or one of its parent folders")));
    bool asked = false;  // were it asked: answered no at once
    QTimer answer;
    answer.setInterval(10);
    connect(&answer, &QTimer::timeout, this, [&asked] {
        if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) {
            asked = true;
            box->reject();
        }
    });
    answer.start();
    QTest::keyClick(tree, Qt::Key_Delete);
    answer.stop();
    QVERIFY(!asked);
    QVERIFY(Toasts(window).contains(QStringLiteral(
        "Cannot delete: this is the current location or one of its parent folders")));
    QVERIFY(QFileInfo::exists(series + QStringLiteral("/Vol 1/002.png")));
    QVERIFY(window.IsPreviewMode());
    QCOMPARE(window.GetNavigator().GetLocation().host, series + QStringLiteral("/Vol 1"));

    // The thumbnails of the series: Vol 1 is one of its items.
    Action(window, "action_global_toggle_thumbnail_mode")->trigger();
    NavigateAndWait(window, series);
    QTRY_COMPARE(TreeCurrent(window), series);
    QVERIFY(!enabled(series, "actionTreeRename"));
    QVERIFY(!enabled(series, "actionTreeDelete"));
    QVERIFY(enabled(series + QStringLiteral("/Vol 1"), "actionTreeRename"));
    QVERIFY(enabled(series + QStringLiteral("/Vol 1"), "actionTreeDelete"));

    // A name given once the location has gone into it (its editor opened
    // before, Alt+← meanwhile, say): not renamed, why told. The hints of the
    // location left are gone (ClearHints()): this one is new.
    NavigateAndWait(window, series + QStringLiteral("/Vol 2"));
    QVERIFY(!Toasts(window).contains(QStringLiteral(
        "Cannot rename: this is the current location or one of its parent folders")));
    model.setData(model.IndexOf(VfsPath{series + QStringLiteral("/Vol 2"), QString()}),
                  QStringLiteral("Volume 2"));  // false always: as it is until renamed
    QVERIFY(QFileInfo::exists(series + QStringLiteral("/Vol 2")));
    QVERIFY(!QFileInfo::exists(series + QStringLiteral("/Volume 2")));
    QVERIFY(Toasts(window).contains(QStringLiteral(
        "Cannot rename: this is the current location or one of its parent folders")));
}

void TestMainWindow::undo_aModeOfPages_theTreesRenameUndoneThere()
{
    // M28.5-18 (the modes of pages undoing what changes no page there): a
    // folder renamed in the tree in the preview mode, Ctrl+Z there renames
    // it back, the page as it was; what it undid told (M28.5-20).
    const QString series = Data(QStringLiteral("系列"));
    CreateImages(series + QStringLiteral("/Vol 1"),
                 {QStringLiteral("001.png"), QStringLiteral("002.png")});
    CreateImages(series + QStringLiteral("/Vol 2"), {QStringLiteral("001.png")});
    settings_->SetBarMode(LayoutBar::Left, BarMode::Shown);
    settings_->SetLeftPanelPinned(true);
    MainWindow window(*settings_, paths_);
    window.resize(900, 600);
    window.SetFolderTreeRoots({{VfsPath{data_->path(), QString()}, QStringLiteral("資料")}});
    FolderTreeModel& model = window.GetFolderTreeModel();
    auto* tree = window.findChild<QTreeView*>(QStringLiteral("folderTree"));
    EnterPreviewIn(window, series + QStringLiteral("/Vol 1"), 1);
    QTest::mouseClick(FolderTreeButton(window), Qt::LeftButton);
    QTRY_COMPARE(TreeCurrent(window), series + QStringLiteral("/Vol 1"));
    QTRY_VERIFY(IsTreeDrawn(window));
    const std::unique_ptr<QMenu> menu(window.CreateFolderTreeMenu(
        model.IndexOf(VfsPath{series + QStringLiteral("/Vol 2"), QString()})));
    menu->findChild<QAction*>(QStringLiteral("actionTreeRename"))->trigger();
    auto* editor = tree->findChild<QLineEdit*>();
    QVERIFY(editor != nullptr);
    editor->setText(QStringLiteral("Volume 2"));
    QTest::keyClick(editor, Qt::Key_Return);
    QTRY_VERIFY(QFileInfo::exists(series + QStringLiteral("/Volume 2")));
    QAction* undo = Action(window, "action_global_undo");
    QTRY_VERIFY(undo->isEnabled());
    QTest::keyClick(Preview(window), Qt::Key_Z, Qt::ControlModifier);
    QTRY_VERIFY(QFileInfo::exists(series + QStringLiteral("/Vol 2")));
    QVERIFY(!QFileInfo::exists(series + QStringLiteral("/Volume 2")));
    QVERIFY(window.IsPreviewMode());
    QCOMPARE(Preview(window)->GetPageIndex(), 1);
    QTRY_VERIFY(model.IndexOf(VfsPath{series + QStringLiteral("/Vol 2"), QString()}).isValid());
    QVERIFY(
        Toasts(window).contains(QStringLiteral("Rename undone: \"Volume 2\" is \"Vol 2\" again")));
}

void TestMainWindow::redo_bothKeys_theRenameDoneAgainWithAHint()
{
    // docs/milestones/M29.5-tree-jump-redo.md, 設計重點 5: undone, Ctrl+Shift+Z
    // does it again, as Ctrl+Y does; what it did again told, as undoing.
    // In the preview mode too: a folder of the tree, no page.
    const QString series = Data(QStringLiteral("系列"));
    CreateImages(series + QStringLiteral("/Vol 1"),
                 {QStringLiteral("001.png"), QStringLiteral("002.png")});
    CreateImages(series + QStringLiteral("/Vol 2"), {QStringLiteral("001.png")});
    settings_->SetBarMode(LayoutBar::Left, BarMode::Shown);
    settings_->SetLeftPanelPinned(true);
    MainWindow window(*settings_, paths_);
    window.resize(900, 600);
    window.SetFolderTreeRoots({{VfsPath{data_->path(), QString()}, QStringLiteral("資料")}});
    FolderTreeModel& model = window.GetFolderTreeModel();
    auto* tree = window.findChild<QTreeView*>(QStringLiteral("folderTree"));
    EnterPreviewIn(window, series + QStringLiteral("/Vol 1"), 1);
    QTest::mouseClick(FolderTreeButton(window), Qt::LeftButton);
    QTRY_COMPARE(TreeCurrent(window), series + QStringLiteral("/Vol 1"));
    QTRY_VERIFY(IsTreeDrawn(window));
    const std::unique_ptr<QMenu> menu(window.CreateFolderTreeMenu(
        model.IndexOf(VfsPath{series + QStringLiteral("/Vol 2"), QString()})));
    menu->findChild<QAction*>(QStringLiteral("actionTreeRename"))->trigger();
    auto* editor = tree->findChild<QLineEdit*>();
    QVERIFY(editor != nullptr);
    editor->setText(QStringLiteral("Volume 2"));
    QTest::keyClick(editor, Qt::Key_Return);
    QTRY_VERIFY(QFileInfo::exists(series + QStringLiteral("/Volume 2")));
    QAction* undo = Action(window, "action_global_undo");
    QAction* redo = Action(window, "action_global_redo");
    QTRY_VERIFY(undo->isEnabled());
    QVERIFY(!redo->isEnabled());
    const QString again = QStringLiteral("Rename redone: \"Vol 2\" is \"Volume 2\" again");
    for (const auto modifiers :
         {Qt::ControlModifier | Qt::ShiftModifier, Qt::KeyboardModifiers(Qt::ControlModifier)}) {
        QTest::keyClick(Preview(window), Qt::Key_Z, Qt::ControlModifier);
        QTRY_VERIFY(QFileInfo::exists(series + QStringLiteral("/Vol 2")));
        QTRY_VERIFY(redo->isEnabled());
        QCOMPARE(redo->text(), QStringLiteral("Re&do Rename"));
        const Qt::Key key = modifiers.testFlag(Qt::ShiftModifier) ? Qt::Key_Z : Qt::Key_Y;
        QTest::keyClick(Preview(window), key, modifiers);
        QTRY_VERIFY(QFileInfo::exists(series + QStringLiteral("/Volume 2")));
        QVERIFY(!QFileInfo::exists(series + QStringLiteral("/Vol 2")));
        QTRY_VERIFY(Toasts(window).contains(again));
        QVERIFY(window.IsPreviewMode());
        QCOMPARE(Preview(window)->GetPageIndex(), 1);
        QTRY_VERIFY(undo->isEnabled());
    }
}

void TestMainWindow::folderTree_newFolder_madeInItsItemItsNameEdited()
{
    // 設計重點 9.2: made in the folder of the item ("New folder"), which is
    // listed with it; its name then edited in the tree.
    const QString series = Data(QStringLiteral("系列"));
    CreateImages(series + QStringLiteral("/第1卷"), {QStringLiteral("001.png")});
    MainWindow window(*settings_, paths_);
    window.resize(900, 600);
    window.SetFolderTreeRoots({{VfsPath{data_->path(), QString()}, QStringLiteral("資料")}});
    FolderTreeModel& model = window.GetFolderTreeModel();
    auto* tree = window.findChild<QTreeView*>(QStringLiteral("folderTree"));
    NavigateAndWait(window, series);
    ShowWithFocusInList(window);
    QTest::mouseClick(FolderTreeButton(window), Qt::LeftButton);
    QTRY_VERIFY(model.IndexOf(VfsPath{series + QStringLiteral("/第1卷"), QString()}).isValid());
    const std::unique_ptr<QMenu> menu(window.CreateFolderTreeMenu(
        model.IndexOf(VfsPath{series + QStringLiteral("/第1卷"), QString()})));
    menu->findChild<QAction*>(QStringLiteral("actionTreeNewFolder"))->trigger();
    QVERIFY(QFileInfo(series + QStringLiteral("/第1卷/New folder")).isDir());
    QTRY_VERIFY(tree->findChild<QLineEdit*>() != nullptr);
    auto* editor = tree->findChild<QLineEdit*>();
    QTRY_VERIFY(editor->hasFocus());
    QCOMPARE(TreeCurrent(window), series + QStringLiteral("/第1卷/New folder"));
    editor->setText(QStringLiteral("extras"));
    QTest::keyClick(editor, Qt::Key_Return);
    QTRY_VERIFY(QFileInfo(series + QStringLiteral("/第1卷/extras")).isDir());
    QTRY_VERIFY(
        model.IndexOf(VfsPath{series + QStringLiteral("/第1卷/extras"), QString()}).isValid());
}

void TestMainWindow::folderTree_f2AndDelete_theTreesItemNotTheThumbnails()
{
    // 設計重點 7.5: with the keys in the tree, F2 edits its item's name and
    // Delete asks to delete its item; the thumbnails' selection stays.
    const QString series = Data(QStringLiteral("系列"));
    CreateImages(series + QStringLiteral("/第1卷"), {QStringLiteral("001.png")});
    CreateImages(series, {QStringLiteral("cover.png")});
    MainWindow window(*settings_, paths_);
    window.resize(900, 600);
    window.SetFolderTreeRoots({{VfsPath{data_->path(), QString()}, QStringLiteral("資料")}});
    auto* tree = window.findChild<QTreeView*>(QStringLiteral("folderTree"));
    NavigateAndWait(window, series);
    ShowWithFocusInList(window);
    MakeCurrent(window, QStringLiteral("cover.png"));
    Action(window, "action_global_toggle_folder_tree")->trigger();  // the keys to the tree
    QTRY_COMPARE(TreeCurrent(window), series);
    QTRY_VERIFY(IsTreeDrawn(window));
    QTest::keyClick(tree, Qt::Key_Down);
    QCOMPARE(TreeCurrent(window), series + QStringLiteral("/第1卷"));
    const std::shared_ptr<QString> asked = AnswerNextMessageBox(false);
    QTest::keyClick(tree, Qt::Key_Delete);
    QVERIFY(asked->contains(QStringLiteral("第1卷")));
    QVERIFY(QFileInfo::exists(series + QStringLiteral("/cover.png")));
    QCOMPARE(List(window)->currentIndex().data().toString(), QStringLiteral("cover.png"));
    QTest::keyClick(tree, Qt::Key_F2);
    auto* editor = tree->findChild<QLineEdit*>();
    QVERIFY(editor != nullptr);
    QCOMPARE(editor->text(), QStringLiteral("第1卷"));
    QTest::keyClick(editor, Qt::Key_Escape);  // cancelled: the panel stays
    QVERIFY(PanelOf(window)->isVisible());
    QVERIFY(QFileInfo::exists(series + QStringLiteral("/第1卷")));
}

void TestMainWindow::folderTree_dragOver_takesAFolderRefusesWhatCannotTakeThem()
{
    // docs/milestones/M28.5-left-bar.md, 設計重點 9.4, 9.5: the thumbnails'
    // items over a folder or a drive: taken, framed; over an archive, their
    // own folder, one of them or a folder in one: refused (the forbidden
    // cursor); over the empty space, nothing; while another file operation
    // runs, refused.
    const QString series = Data(QStringLiteral("系列"));
    CreateImages(series + QStringLiteral("/第1卷/附錄"), {QStringLiteral("001.png")});
    CreateImages(series + QStringLiteral("/第2卷"), {QStringLiteral("x.png")});
    CreateZip(series + QStringLiteral("/第3卷.zip"),
              {test::ZipEntry{.name = "001.png", .data = "x"}});
    settings_->SetLeftPanelPinned(true);
    MainWindow window(*settings_, paths_);
    window.resize(900, 600);
    window.SetFolderTreeRoots({{VfsPath{data_->path(), QString()}, QStringLiteral("資料")}});
    FolderTreeModel& model = window.GetFolderTreeModel();
    auto* tree = window.findChild<FolderTreeView*>();
    NavigateAndWait(window, series);
    ShowWithFocusInList(window);
    QTest::mouseClick(FolderTreeButton(window), Qt::LeftButton);
    QTRY_VERIFY(model.IndexOf(VfsPath{series + QStringLiteral("/第2卷"), QString()}).isValid());
    QTRY_VERIFY(IsTreeDrawn(window));
    const auto over = [tree, &model](const QString& host) {
        const QModelIndex index = model.IndexOf(VfsPath{host, QString()});
        tree->expand(index.parent());
        tree->scrollTo(index);
        return tree->viewport()->mapToGlobal(tree->visualRect(index).center());
    };
    const std::unique_ptr<QMimeData> data(
        ThumbnailModel::MimeOf({VfsPath{series + QStringLiteral("/第1卷"), QString()}}));
    QCOMPARE(tree->DragOver(*data, over(series + QStringLiteral("/第2卷"))), DropAnswer::Take);
    QCOMPARE(tree->DragOver(*data, over(data_->path())), DropAnswer::Take);  // the root
    QCOMPARE(tree->DragOver(*data, over(series + QStringLiteral("/第3卷.zip"))),
             DropAnswer::Refuse);
    QCOMPARE(tree->DragOver(*data, over(series)), DropAnswer::Refuse);  // where it is
    QCOMPARE(tree->DragOver(*data, over(series + QStringLiteral("/第1卷"))), DropAnswer::Refuse);
    QTRY_VERIFY(
        model.IndexOf(VfsPath{series + QStringLiteral("/第1卷/附錄"), QString()}).isValid());
    QCOMPARE(tree->DragOver(*data, over(series + QStringLiteral("/第1卷/附錄"))),
             DropAnswer::Refuse);
    const QPoint empty = tree->viewport()->mapToGlobal(QPoint(5, tree->viewport()->height() - 5));
    QVERIFY(!tree->indexAt(tree->viewport()->mapFromGlobal(empty)).isValid());
    QCOMPARE(tree->DragOver(*data, empty), DropAnswer::None);
    emit window.GetFileActions().BusyChanged(true);
    QCOMPARE(tree->DragOver(*data, over(series + QStringLiteral("/第2卷"))), DropAnswer::Refuse);
    emit window.GetFileActions().BusyChanged(false);
    QCOMPARE(tree->DragOver(*data, over(series + QStringLiteral("/第2卷"))), DropAnswer::Take);
    // Only bookmarked (the tree's drives, the location, M28.5-19): refused.
    ThumbnailModel::MarkNotMovable(data.get());
    QCOMPARE(tree->DragOver(*data, over(series + QStringLiteral("/第2卷"))), DropAnswer::Refuse);
    tree->DragLeft();
}

void TestMainWindow::folderTree_drop_movesTheItemsThereTheTreeFollows()
{
    // 設計重點 9.4: let go over a folder, the items moved there, as onto the
    // thumbnails' folders (M18.3); in the tree where they are now, not where
    // they were (設計重點 5.5); undone, the tree too.
    const QString series = Data(QStringLiteral("系列"));
    CreateImages(series + QStringLiteral("/第1卷"), {QStringLiteral("001.png")});
    CreateImages(series + QStringLiteral("/第1卷/特典"), {QStringLiteral("001.png")});
    CreateImages(series + QStringLiteral("/第2卷"), {QStringLiteral("x.png")});
    settings_->SetLeftPanelPinned(true);
    MainWindow window(*settings_, paths_);
    window.resize(900, 600);
    window.SetFolderTreeRoots({{VfsPath{data_->path(), QString()}, QStringLiteral("資料")}});
    FolderTreeModel& model = window.GetFolderTreeModel();
    auto* tree = window.findChild<FolderTreeView*>();
    NavigateAndWait(window, series + QStringLiteral("/第1卷"));
    ShowWithFocusInList(window);
    QTest::mouseClick(FolderTreeButton(window), Qt::LeftButton);
    const VfsPath extra{series + QStringLiteral("/第1卷/特典"), QString()};
    const VfsPath volume{series + QStringLiteral("/第2卷"), QString()};
    QTRY_VERIFY(model.IndexOf(extra).isValid());
    QTRY_VERIFY(model.IndexOf(volume).isValid());
    QTRY_VERIFY(IsTreeDrawn(window));
    // Where they go listed already (expanded): listed again after.
    model.fetchMore(model.IndexOf(volume));
    QTRY_VERIFY(model.IsListed(model.IndexOf(volume)));
    QCOMPARE(model.rowCount(model.IndexOf(volume)), 0);
    tree->scrollTo(model.IndexOf(volume));
    const QPoint at =
        tree->viewport()->mapToGlobal(tree->visualRect(model.IndexOf(volume)).center());
    const std::unique_ptr<QMimeData> data(ThumbnailModel::MimeOf({extra}));
    QCOMPARE(tree->DragOver(*data, at), DropAnswer::Take);
    tree->Drop(*data, at);
    QTRY_VERIFY(QFileInfo::exists(series + QStringLiteral("/第2卷/特典/001.png")));
    QVERIFY(!QFileInfo::exists(extra.host));
    QTRY_VERIFY(
        model.IndexOf(VfsPath{series + QStringLiteral("/第2卷/特典"), QString()}).isValid());
    QTRY_VERIFY(!model.IndexOf(extra).isValid());  // the thumbnails listed again
    Action(window, "action_global_undo")->trigger();
    QTRY_VERIFY(QFileInfo::exists(extra.host));
    QTRY_VERIFY(
        !model.IndexOf(VfsPath{series + QStringLiteral("/第2卷/特典"), QString()}).isValid());
    QTRY_VERIFY(model.IndexOf(extra).isValid());
}

void TestMainWindow::folderTree_dropOnADriveNameTaken_askedAsMoving()
{
    // 設計重點 9.4: onto a drive (here the tree's root) as onto a folder; a
    // name there already: asked as when moving into a thumbnails' folder
    // (M18.3), Enter keeping both.
    const QString series = Data(QStringLiteral("系列"));
    CreateImages(series, {QStringLiteral("001.png")});
    CreateImages(data_->path(), {QStringLiteral("001.png")});
    settings_->SetLeftPanelPinned(true);
    MainWindow window(*settings_, paths_);
    window.resize(900, 600);
    window.SetFolderTreeRoots({{VfsPath{data_->path(), QString()}, QStringLiteral("資料")}});
    FolderTreeModel& model = window.GetFolderTreeModel();
    auto* tree = window.findChild<FolderTreeView*>();
    NavigateAndWait(window, series);
    ShowWithFocusInList(window);
    QTest::mouseClick(FolderTreeButton(window), Qt::LeftButton);
    const VfsPath root{data_->path(), QString()};
    QTRY_VERIFY(model.IndexOf(VfsPath{series, QString()}).isValid());
    QTRY_VERIFY(IsTreeDrawn(window));
    tree->scrollTo(model.IndexOf(root));
    const QPoint at = tree->viewport()->mapToGlobal(tree->visualRect(model.IndexOf(root)).center());
    const std::unique_ptr<QMimeData> data(
        ThumbnailModel::MimeOf({VfsPath{series + QStringLiteral("/001.png"), QString()}}));
    QCOMPARE(tree->DragOver(*data, at), DropAnswer::Take);
    QString asked;
    QTimer answer;
    answer.setInterval(10);
    connect(&answer, &QTimer::timeout, this, [&answer, &asked] {
        auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
        if (box == nullptr) {
            return;
        }
        answer.stop();
        asked = box->informativeText();
        box->defaultButton()->click();  // keeping both
    });
    answer.start();
    tree->Drop(*data, at);
    QTRY_VERIFY(QFileInfo::exists(Data(QStringLiteral("001 (2).png"))));
    QVERIFY(QFileInfo::exists(Data(QStringLiteral("001.png"))));
    QVERIFY(!QFileInfo::exists(series + QStringLiteral("/001.png")));
    QVERIFY2(asked.contains(QStringLiteral("Moved in:")), qPrintable(asked));
}

void TestMainWindow::folderTree_dragOverACollapsedFolder_expandedAfterAMoment()
{
    // 設計重點 9.4: a folder with folders under the drag a moment is
    // expanded, as File Explorer's; near the bottom, the tree scrolls.
    const QString series = Data(QStringLiteral("系列"));
    CreateImages(series + QStringLiteral("/第1卷/附錄"), {QStringLiteral("001.png")});
    CreateImages(series + QStringLiteral("/第2卷"), {QStringLiteral("001.png")});
    for (int each = 0; each < 40; ++each) {
        QVERIFY(QDir().mkpath(Data(QStringLiteral("其他/%1").arg(each, 2, 10, QChar(u'0')))));
    }
    settings_->SetLeftPanelPinned(true);
    MainWindow window(*settings_, paths_);
    window.resize(900, 600);
    window.SetFolderTreeRoots({{VfsPath{data_->path(), QString()}, QStringLiteral("資料")}});
    FolderTreeModel& model = window.GetFolderTreeModel();
    auto* tree = window.findChild<FolderTreeView*>();
    NavigateAndWait(window, series + QStringLiteral("/第2卷"));
    ShowWithFocusInList(window);
    QTest::mouseClick(FolderTreeButton(window), Qt::LeftButton);
    QTRY_VERIFY(model.IndexOf(VfsPath{series + QStringLiteral("/第1卷"), QString()}).isValid());
    QTRY_VERIFY(IsTreeDrawn(window));
    const QModelIndex volume = model.IndexOf(VfsPath{series + QStringLiteral("/第1卷"), QString()});
    QVERIFY(!tree->isExpanded(volume));
    const std::unique_ptr<QMimeData> data(
        ThumbnailModel::MimeOf({VfsPath{series + QStringLiteral("/第2卷/001.png"), QString()}}));
    tree->scrollTo(volume);
    tree->DragOver(*data, tree->viewport()->mapToGlobal(tree->visualRect(volume).center()));
    QTRY_VERIFY(tree->isExpanded(volume));
    QTRY_VERIFY(
        model.IndexOf(VfsPath{series + QStringLiteral("/第1卷/附錄"), QString()}).isValid());

    // Near the bottom: scrolled down (the 40 folders expanded first).
    const QModelIndex others = model.IndexOf(VfsPath{Data(QStringLiteral("其他")), QString()});
    model.fetchMore(others);
    tree->expand(others);
    QTRY_VERIFY(tree->verticalScrollBar()->maximum() > 0);
    tree->verticalScrollBar()->setValue(0);
    tree->DragOver(*data,
                   tree->viewport()->mapToGlobal(QPoint(10, tree->viewport()->height() - 2)));
    QTRY_VERIFY(tree->verticalScrollBar()->value() > 0);
    tree->DragLeft();
}

void TestMainWindow::layoutMenu_settingsChanged_checksAsSet()
{
    // Changed in the settings dialog: the menu as they are.
    MainWindow window(*settings_, paths_);
    settings_->SetBarMode(LayoutBar::Top, BarMode::AutoHide);
    window.ApplySettings();
    QVERIFY(!Action(window, "actionLayoutTopBar")->isChecked());
    QVERIFY(Action(window, "actionLayoutBottomBar")->isChecked());
    QVERIFY(!Action(window, "actionLayoutLeftBar")->isChecked());
    settings_->SetBarMode(LayoutBar::Top, BarMode::Shown);
    settings_->SetBarMode(LayoutBar::Bottom, BarMode::AutoHide);
    settings_->SetBarMode(LayoutBar::Left, BarMode::Shown);
    window.ApplySettings();
    QVERIFY(Action(window, "actionLayoutTopBar")->isChecked());
    QVERIFY(!Action(window, "actionLayoutBottomBar")->isChecked());
    QVERIFY(Action(window, "actionLayoutLeftBar")->isChecked());
}

void TestMainWindow::controlBars_alt_showsTheTopOnesForTheMenus()
{
    // As in Windows: Alt goes to the menus, which come with their bar.
    settings_->SetBarMode(LayoutBar::Top, BarMode::AutoHide);
    const QString album = Data(QStringLiteral("畫冊"));
    CreateImages(album, {QStringLiteral("001.png"), QStringLiteral("002.png")});
    MainWindow window(*settings_, paths_);
    EnterPreviewIn(window, album, 0);
    QVERIFY(!ToolBar(window)->isVisible());
    QTest::keyClick(Preview(window), Qt::Key_Alt);
    QVERIFY(IsTopBarShown(window));
}

void TestMainWindow::controlBars_altThenMenusLeft_hideWithoutTheMouse()
{
    // Shown by Alt, the bar goes again once the menus are left (the page has
    // the keys again), though the mouse never came or went.
    settings_->SetBarMode(LayoutBar::Top, BarMode::AutoHide);
    const QString album = Data(QStringLiteral("畫冊"));
    CreateImages(album, {QStringLiteral("001.png"), QStringLiteral("002.png")});
    MainWindow window(*settings_, paths_);
    EnterPreviewIn(window, album, 0);
    QTest::keyClick(Preview(window), Qt::Key_Alt);
    QVERIFY(IsTopBarShown(window));
    // The menus with the keys once Alt is released (R2-U100, M31.5), then
    // the page again.
    QTRY_VERIFY(window.menuBar()->hasFocus());
    Preview(window)->setFocus();
    QTRY_VERIFY(!IsTopBarShown(window));
}

void TestMainWindow::controlBars_altWithAnotherKey_topBarStaysHidden()
{
    // R2-U100 (M31.5): every key with Alt (Alt+↓ to the next folder, Alt+←)
    // floated the auto-hidden top bar over the page for a second; it floats
    // as Alt is released with no other key pressed meanwhile, as Windows
    // enters the menu bar then.
    settings_->SetBarMode(LayoutBar::Top, BarMode::AutoHide);
    const QString album = Data(QStringLiteral("畫冊"));
    CreateImages(album, {QStringLiteral("001.png"), QStringLiteral("002.png")});
    MainWindow window(*settings_, paths_);
    EnterPreviewIn(window, album, 0);
    QTest::keyPress(Preview(window), Qt::Key_Alt);
    QVERIFY(!IsTopBarShown(window));
    QTest::keyClick(Preview(window), Qt::Key_Down, Qt::AltModifier);  // no folder after it
    QTest::keyRelease(Preview(window), Qt::Key_Alt, Qt::AltModifier);
    QVERIFY(!IsTopBarShown(window));
}

void TestMainWindow::controlBars_altAlone_menuBarHasTheKeys()
{
    // R2-U100 (M31.5): Alt alone floats the bar as it is released, the menu
    // bar with the keys (its first menu marked), as Windows enters it.
    settings_->SetBarMode(LayoutBar::Top, BarMode::AutoHide);
    const QString album = Data(QStringLiteral("畫冊"));
    CreateImages(album, {QStringLiteral("001.png"), QStringLiteral("002.png")});
    MainWindow window(*settings_, paths_);
    EnterPreviewIn(window, album, 0);
    QTest::keyPress(Preview(window), Qt::Key_Alt);
    QVERIFY(!IsTopBarShown(window));
    QTest::keyRelease(Preview(window), Qt::Key_Alt, Qt::AltModifier);
    QVERIFY(IsTopBarShown(window));
    QTRY_VERIFY(window.menuBar()->hasFocus());
    QVERIFY(window.menuBar()->activeAction() != nullptr);
    QTest::keyClick(window.menuBar(), Qt::Key_Escape);  // out of the menus
    QTRY_VERIFY(!window.menuBar()->hasFocus());
}

void TestMainWindow::controlBars_altAndAMenuLetter_opensItsMenuWithTheBar()
{
    // R2-U100 (M31.5): with Alt and a menu's letter the bar floats at once,
    // for the menu to open (Alt+F, the File menu), as before. The menus with
    // their letters on macOS too, where Qt gives them none (M31.5-02).
    const auto letters = MenuLettersOn();
    settings_->SetBarMode(LayoutBar::Top, BarMode::AutoHide);
    const QString album = Data(QStringLiteral("畫冊"));
    CreateImages(album, {QStringLiteral("001.png"), QStringLiteral("002.png")});
    MainWindow window(*settings_, paths_);
    EnterPreviewIn(window, album, 0);
    QTest::keyClick(Preview(window), Qt::Key_F, Qt::AltModifier);
    QVERIFY(IsTopBarShown(window));
    QTRY_VERIFY(QApplication::activePopupWidget() != nullptr);
    QCOMPARE(QApplication::activePopupWidget()->objectName(), QStringLiteral("menuFile"));
    QApplication::activePopupWidget()->close();
}

void TestMainWindow::controlBars_tab_stayWhileTheMouseMovesOverThePage()
{
    // R2-U107 (M31.5): the bars Tab floated began to hide as the mouse moved
    // over the page (towards the toolbar, say); they stay until Tab again,
    // or until the mouse has been over one and left it.
    settings_->SetBarMode(LayoutBar::Top, BarMode::AutoHide);
    settings_->SetBarMode(LayoutBar::Bottom, BarMode::AutoHide);
    const QString album = Data(QStringLiteral("畫冊"));
    CreateImages(album, {QStringLiteral("001.png"), QStringLiteral("002.png")});
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    EnterPreviewIn(window, album, 0);
    window.layout()->activate();
    QTest::keyClick(Preview(window), Qt::Key_Tab);
    QVERIFY(IsTopBarShown(window));
    MoveMouseTo(&window, QPoint(400, 300));
    QVERIFY(!window.GetTopBarHideTimer().isActive());
    QVERIFY(IsTopBarShown(window));
    QVERIFY(IsBottomBarShown(window));
    // Over the top one and away: it hides as one called out by the mouse.
    MoveMouseTo(&window, QPoint(400, 2));
    MoveMouseTo(&window, QPoint(400, 300));
    QTRY_VERIFY(!IsTopBarShown(window));
}

void TestMainWindow::controlBars_oneInUse_othersHideAsUsual()
{
    // R2-U108 (M31.5): a bar in use (the keys in the location field, in the
    // pinned folder tree) kept the others floating over the page too; it
    // keeps itself only.
    settings_->SetBarMode(LayoutBar::Top, BarMode::AutoHide);
    settings_->SetBarMode(LayoutBar::Bottom, BarMode::AutoHide);
    const QString album = Data(QStringLiteral("畫冊"));
    CreateImages(album, {QStringLiteral("001.png"), QStringLiteral("002.png")});
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    EnterPreviewIn(window, album, 0);
    window.layout()->activate();
    QTest::keyClick(Preview(window), Qt::Key_L, Qt::ControlModifier);
    auto* location = window.findChild<QLineEdit*>(QStringLiteral("locationEdit"));
    QTRY_VERIFY(location->hasFocus());
    QVERIFY(IsTopBarShown(window));
    MoveMouseTo(&window, QPoint(400, 598));  // the bottom bar's place
    QTRY_VERIFY(IsBottomBarShown(window));
    MoveMouseTo(&window, QPoint(400, 300));
    QTRY_VERIFY(!IsBottomBarShown(window));
    QVERIFY(IsTopBarShown(window));  // in use
    QVERIFY(location->hasFocus());
}

void TestMainWindow::menus_closedByAPressOnThePage_givenAgainOnlyWhereItDoesNothing()
{
    // R2-U150 (M31.5): on Windows Qt gives the press that closes a menu
    // again to what is under it; M23 kept the left button's from the page
    // for the page's own menu only. For any menu of the window (the menu
    // bar's here), not when the button does something on the page: the left
    // one, the middle one and the right one with an action (the middle one's
    // is full screen by default); the right one opening the page's menu is
    // given again. In the reading mode too. Offscreen nothing is given
    // again: the menu's attribute says.
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    EnterPreviewAt(window, 2);
    auto* menu = window.findChild<QMenu*>(QStringLiteral("menuView"));
    QToolBar* toolbar = ToolBar(window);
    const QPoint on_toolbar =
        toolbar->mapToGlobal(QPoint(toolbar->width() - 5, toolbar->height() / 2));
    // 1 given again, 0 not; -1 when the menu is there.
    const auto given_again = [&window, menu](QPoint global, Qt::MouseButton button) {
        menu->popup(window.mapToGlobal(QPoint(5, 30)));
        const QPoint at = menu->mapFromGlobal(global);
        if (menu->rect().contains(at)) {
            return -1;
        }
        QTest::mousePress(menu, button, {}, at);
        const bool again = !menu->testAttribute(Qt::WA_NoMouseReplay);
        QTest::mouseRelease(menu, button, {}, at);
        menu->hide();
        return again ? 1 : 0;
    };
    const auto on_page = [&window] {
        QWidget* view =
            window.IsReadingMode() ? Reading(window)->viewport() : Preview(window)->viewport();
        return view->mapToGlobal(QPoint(view->width() * 3 / 4, view->height() / 2));
    };
    const int page = Preview(window)->GetPageIndex();
    QCOMPARE(given_again(on_page(), Qt::LeftButton), 0);
    QCOMPARE(given_again(on_toolbar, Qt::LeftButton), 1);
    QCOMPARE(given_again(on_page(), Qt::RightButton), 1);
    QCOMPARE(given_again(on_page(), Qt::MiddleButton), 0);
    settings_->SetMouseAction(KeyContext::PreviewMode, MouseInput::MiddleClick, std::nullopt);
    settings_->SetMouseAction(KeyContext::PreviewMode, MouseInput::RightClick,
                              KeyAction::ToggleFullscreen);
    QCOMPARE(given_again(on_page(), Qt::MiddleButton), 1);
    QCOMPARE(given_again(on_page(), Qt::RightButton), 0);
    QCOMPARE(Preview(window)->GetPageIndex(), page);
    Action(window, "action_global_toggle_reading_mode")->trigger();
    QTRY_VERIFY(window.IsReadingMode());
    QCOMPARE(given_again(on_page(), Qt::LeftButton), 0);
    QCOMPARE(given_again(on_page(), Qt::RightButton), 1);   // the reading mode's own
    QCOMPARE(given_again(on_page(), Qt::MiddleButton), 0);  // full screen
}

void TestMainWindow::goToPage_hint_saysATouchpadSwipesSideways()
{
    // R3-U56 (M31.5, 待確認問題 6 的 (5) B): going to a page, a touchpad
    // moves the target swiped sideways, not down and up (M29.5-01); the hint
    // did not say so (the user guide did).
    const QString album = Data(QStringLiteral("畫冊"));
    CreateImages(album,
                 {QStringLiteral("001.png"), QStringLiteral("002.png"), QStringLiteral("003.png")});
    MainWindow window(*settings_, paths_);
    EnterPreviewIn(window, album, 0);
    QTest::keyClick(Preview(window), Qt::Key_G, Qt::ControlModifier);
    const auto* hint = window.findChild<ElidedLabel*>(QStringLiteral("pageNameLabel"));
    QTRY_VERIFY(hint->GetFullText().contains(QStringLiteral("Esc")));
    QVERIFY2(hint->GetFullText().contains(QStringLiteral("touchpad sideways")),
             qPrintable(hint->GetFullText()));
}

void TestMainWindow::goToPage_hint_startsWithHowToGo()
{
    // R3-U06, U25 (M33, 待確認問題 4 的 (5)): a hint too long for the bar
    // is elided in its middle; how to go there comes first, so it stays.
    const QString album = Data(QStringLiteral("畫冊"));
    CreateImages(album,
                 {QStringLiteral("001.png"), QStringLiteral("002.png"), QStringLiteral("003.png")});
    {
        MainWindow window(*settings_, paths_);
        EnterPreviewIn(window, album, 0);
        QTest::keyClick(Preview(window), Qt::Key_G, Qt::ControlModifier);
        const auto* hint = window.findChild<ElidedLabel*>(QStringLiteral("pageNameLabel"));
        QTRY_VERIFY(hint->GetFullText().contains(QStringLiteral("Esc")));
        QVERIFY2(hint->GetFullText().startsWith(QStringLiteral("Click a thumbnail, Enter: Go   ")),
                 qPrintable(hint->GetFullText()));
        QVERIFY2(hint->GetFullText().endsWith(QStringLiteral("   Esc: Cancel")),
                 qPrintable(hint->GetFullText()));
    }
    // Without the thumbnails, Enter alone.
    settings_->SetSliderThumbnails(false);
    MainWindow window(*settings_, paths_);
    EnterPreviewIn(window, album, 0);
    QTest::keyClick(Preview(window), Qt::Key_G, Qt::ControlModifier);
    const auto* hint = window.findChild<ElidedLabel*>(QStringLiteral("pageNameLabel"));
    QTRY_VERIFY(hint->GetFullText().contains(QStringLiteral("Esc")));
    QVERIFY2(hint->GetFullText().startsWith(QStringLiteral("Enter: Go   ")),
             qPrintable(hint->GetFullText()));
    QVERIFY2(!hint->GetFullText().contains(QStringLiteral("thumbnail")),
             qPrintable(hint->GetFullText()));
}

void TestMainWindow::goToPage_topBarFloats_thumbnailsStayAgainstTheSlider()
{
    // R3-U59 (M31.5): going to a page (Ctrl+G) with the bars auto-hidden,
    // the top bar floating in moved the page slider up (the window's
    // layout); its thumbnails stayed where they were, over the slider.
    settings_->SetBarMode(LayoutBar::Top, BarMode::AutoHide);
    settings_->SetBarMode(LayoutBar::Bottom, BarMode::AutoHide);
    const QString album = Data(QStringLiteral("畫冊"));
    CreateImages(album,
                 {QStringLiteral("001.png"), QStringLiteral("002.png"), QStringLiteral("003.png")});
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    EnterPreviewIn(window, album, 0);
    window.layout()->activate();
    QTest::keyClick(Preview(window), Qt::Key_G, Qt::ControlModifier);
    auto* thumbnails = window.findChild<PageSliderPreview*>();
    QTRY_VERIFY(thumbnails->isVisible());
    const auto* bar = window.findChild<QWidget*>(QStringLiteral("pageSliderBar"));
    QCOMPARE(thumbnails->geometry().bottom() + 1, bar->y());
    const int before = bar->y();
    MoveMouseTo(&window, QPoint(400, 2));
    QTRY_VERIFY(IsTopBarShown(window));
    window.layout()->activate();
    window.centralWidget()->layout()->activate();
    QVERIFY(bar->y() != before);
    QTRY_COMPARE(thumbnails->geometry().bottom() + 1, bar->y());
}

void TestMainWindow::controlBars_menuOpenedAndClosedWithTheMouseStill_topBarStays()
{
    // M28.5-08 (docs/milestones/M28.5-left-bar.md, 設計重點 2.7): the mouse
    // over the auto-hidden top bar called out, a menu opened and closed again
    // (on its title), the mouse still: the bar stays. As the menu takes the
    // mouse, Windows tells the window that it was left (so does the offscreen
    // platform as the menu shows; sent here too, as it does), and nothing
    // told that the mouse was still over it: the bar went a while after the
    // menu closed.
    settings_->SetBarMode(LayoutBar::Top, BarMode::AutoHide);
    const QString album = Data(QStringLiteral("畫冊"));
    CreateImages(album, {QStringLiteral("001.png"), QStringLiteral("002.png")});
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    EnterPreviewIn(window, album, 0);
    window.layout()->activate();
    MoveMouseTo(&window, QPoint(300, 2));
    QTRY_VERIFY(IsTopBarShown(window));
    auto* view = window.findChild<QMenu*>(QStringLiteral("menuView"));
    view->popup(window.mapToGlobal(QPoint(300, 20)));
    QTRY_VERIFY(QApplication::activePopupWidget() == view);
    QEvent leave(QEvent::Leave);
    QCoreApplication::sendEvent(&window, &leave);
    view->hide();
    QVERIFY(QApplication::activePopupWidget() == nullptr);
    QVERIFY(!window.IsAboutToHide(LayoutBar::Top));
    QVERIFY(IsTopBarShown(window));
}

void TestMainWindow::controlBars_windowLeftAfterAMoveWhileMenuOpen_topBarHidesAfterTheMenu()
{
    // M28.5-08 (設計重點 2.7; code review): the window left after the mouse
    // moved while a menu is open is the mouse's leaving, as Wayland tells it
    // as the mouse goes out over the menu bar (the menu has no moves out of
    // the window there): the bar hides once the menu closed (Esc).
    settings_->SetBarMode(LayoutBar::Top, BarMode::AutoHide);
    const QString album = Data(QStringLiteral("畫冊"));
    CreateImages(album, {QStringLiteral("001.png"), QStringLiteral("002.png")});
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    EnterPreviewIn(window, album, 0);
    window.layout()->activate();
    MoveMouseTo(&window, QPoint(300, 2));
    QTRY_VERIFY(IsTopBarShown(window));
    auto* view = window.findChild<QMenu*>(QStringLiteral("menuView"));
    view->popup(window.mapToGlobal(QPoint(300, 20)));
    QTRY_VERIFY(QApplication::activePopupWidget() == view);
    MoveMouseWhileMenuOpen(view, window.mapToGlobal(QPoint(310, 2)));
    QEvent leave(QEvent::Leave);
    QCoreApplication::sendEvent(&window, &leave);
    view->hide();
    QTRY_VERIFY(!IsTopBarShown(window));
}

void TestMainWindow::controlBars_mouseOverAMenuOverThePage_topBarHidesAfterTheMenu()
{
    // M28.5-08 (設計重點 2.7): the mouse over a menu of the window is where
    // that is over the window: over its part over the top bar, the bar stays;
    // over its part over the page, the bar is to hide, waiting while the menu
    // is open; the menu closed (an item chosen there), it hides. The menu
    // took the mouse after it was over the top bar: the bar stayed until the
    // mouse moved after the menu closed.
    settings_->SetBarMode(LayoutBar::Top, BarMode::AutoHide);
    const QString album = Data(QStringLiteral("畫冊"));
    CreateImages(album, {QStringLiteral("001.png"), QStringLiteral("002.png")});
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    EnterPreviewIn(window, album, 0);
    window.layout()->activate();
    MoveMouseTo(&window, QPoint(300, 2));
    QTRY_VERIFY(IsTopBarShown(window));
    auto* view = window.findChild<QMenu*>(QStringLiteral("menuView"));
    view->popup(window.mapToGlobal(QPoint(300, 20)));
    QTRY_VERIFY(QApplication::activePopupWidget() == view);
    QToolBar* toolbar = ToolBar(window);
    const int below_top_bar = toolbar->mapTo(&window, QPoint(0, toolbar->height())).y();
    const QPoint over_top_bar = window.mapToGlobal(QPoint(320, below_top_bar - 5));
    const QPoint over_page = window.mapToGlobal(QPoint(320, below_top_bar + 40));
    QVERIFY(view->geometry().contains(over_top_bar));
    QVERIFY(view->geometry().contains(over_page));
    MoveMouseWhileMenuOpen(view, over_top_bar);
    QVERIFY(!window.IsAboutToHide(LayoutBar::Top));
    MoveMouseWhileMenuOpen(view, over_page);
    QVERIFY(window.IsAboutToHide(LayoutBar::Top));
    QVERIFY(IsTopBarShown(window));
    view->hide();
    QTRY_VERIFY(!IsTopBarShown(window));
}

void TestMainWindow::controlBars_mouseOverAMenuAtTheLeftEdge_noBarCalledOut()
{
    // M28.5-08 (設計重點 2.7): while a menu is open, the mouse over it where
    // the auto-hidden left bar would be called out calls out none.
    const QString album = Data(QStringLiteral("畫冊"));
    CreateImages(album, {QStringLiteral("001.png"), QStringLiteral("002.png")});
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    EnterPreviewIn(window, album, 0);
    window.layout()->activate();
    MoveMouseTo(&window, QPoint(400, 300));
    QWidget* bar = IconBarOf(window);
    QVERIFY(!bar->isVisible());
    auto* file = window.findChild<QMenu*>(QStringLiteral("menuFile"));
    file->popup(window.mapToGlobal(QPoint(0, 150)));
    QTRY_VERIFY(QApplication::activePopupWidget() == file);
    const QPoint at_edge = window.mapToGlobal(QPoint(2, 250));
    QVERIFY(file->geometry().contains(at_edge));
    MoveMouseWhileMenuOpen(file, at_edge);
    QVERIFY(!window.IsAboutToFloat(LayoutBar::Left));
    QVERIFY(!bar->isVisible());
    file->hide();
}

void TestMainWindow::controlBars_statusBarHidden_toastsAreSeen()
{
    // The bottom bar hidden: the toasts are at the bottom-right of the window
    // (docs/milestones/M9.5-keyboard.md, 圖 4), seen as ever.
    settings_->SetBarMode(LayoutBar::Bottom, BarMode::AutoHide);
    const QString album = Data(QStringLiteral("畫冊"));
    CreateImages(album, {QStringLiteral("001.png"), QStringLiteral("002.png")});
    MainWindow window(*settings_, paths_);
    EnterPreviewIn(window, album, 0);
    QVERIFY(!window.statusBar()->isVisible());
    window.ShowSettingsResetNotice(QStringLiteral("C:/data/settings.json.bad-20261118-101010"));
    QCOMPARE(Toasts(window).size(), 1);
    QWidget* toast = window.findChild<ToastStack*>()->GetToasts().first();
    QVERIFY(toast->isVisible());
    const QRect box(toast->mapTo(&window, QPoint(0, 0)), toast->size());
    QVERIFY(window.rect().contains(box));
    QVERIFY(window.height() - box.bottom() < 40);
    QVERIFY(window.width() - box.right() < 40);
}

void TestMainWindow::previewSettings_areAppliedToThePageAndAtOnce()
{
    // docs/milestones/M7-preview-mode.md, 圖 8.
    settings_->SetPreviewDisplayMode(DisplayMode::OriginalSize);
    settings_->SetReadingDirection(ReadingDirection::LeftToRight);
    settings_->SetPreviewWheelZooms(true);
    settings_->SetPreviewClickToTurn(false);
    settings_->SetAtLastPage(AtLastPage::Stay);
    const QString album = Data(QStringLiteral("畫冊"));
    CreateImages(album, {QStringLiteral("001.png"), QStringLiteral("002.png")});
    MainWindow window(*settings_, paths_);
    EnterPreviewIn(window, album, 0);
    PreviewPanel* preview = Preview(window);
    QCOMPARE(preview->GetDisplayMode(), DisplayMode::OriginalSize);
    QCOMPARE(preview->GetReadingDirection(), ReadingDirection::LeftToRight);
    QVERIFY(preview->GetWheelZooms());
    QCOMPARE(preview->GetClickLayout(), ClickLayout::None);  // the switch of 1.0
    QCOMPARE(preview->GetAtLastPage(), AtLastPage::Stay);

    // Other settings changed: a zoom stays as it is.
    preview->ZoomIn();
    QVERIFY(preview->GetGeometry().IsZoomedManually());
    window.ApplySettings();
    QVERIFY(preview->GetGeometry().IsZoomedManually());

    settings_->SetPreviewDisplayMode(DisplayMode::FitWidth);
    settings_->SetReadingDirection(ReadingDirection::RightToLeft);
    settings_->SetPreviewWheelZooms(false);
    settings_->SetPreviewClickLayout(ClickLayout::AnywhereNext);
    settings_->SetAtLastPage(AtLastPage::FirstPage);
    window.ApplySettings();
    QCOMPARE(preview->GetDisplayMode(), DisplayMode::FitWidth);
    QVERIFY(!preview->GetGeometry().IsZoomedManually());
    QCOMPARE(preview->GetReadingDirection(), ReadingDirection::RightToLeft);
    QVERIFY(!preview->GetWheelZooms());
    QCOMPARE(preview->GetClickLayout(), ClickLayout::AnywhereNext);
    QCOMPARE(preview->GetAtLastPage(), AtLastPage::FirstPage);
}

void TestMainWindow::previewSettings_displayModeAndDirectionChosenInThePreview_areSaved()
{
    // The display mode follows what is chosen in the preview mode (圖 8); so
    // does the reading direction, until books keep theirs (M13).
    MainWindow window(*settings_, paths_);
    EnterPreviewAt(window, 2);
    QTest::keyClick(Preview(window), Qt::Key_M);  // fit in the window, then the custom scale
    QCOMPARE(settings_->GetPreviewDisplayMode(), DisplayMode::CustomScale);
    Action(window, "actionLeftToRight")->trigger();
    QCOMPARE(settings_->GetReadingDirection(), ReadingDirection::LeftToRight);
    QTRY_COMPARE(SavedSettings()->GetPreviewDisplayMode(), DisplayMode::CustomScale);
    QCOMPARE(SavedSettings()->GetReadingDirection(), ReadingDirection::LeftToRight);
}

void TestMainWindow::previewSettings_customScale_appliedShownAndSaved()
{
    // M14 (M12-R2): the custom scale of the settings; the toolbar's button
    // names it; changed in the preview mode, it is saved.
    settings_->SetPreviewCustomScale(150);
    settings_->SetPreviewDisplayMode(DisplayMode::CustomScale);
    MainWindow window(*settings_, paths_);
    EnterPreviewAt(window, 2);
    QCOMPARE(Preview(window)->GetDisplayMode(), DisplayMode::CustomScale);
    QCOMPARE(Preview(window)->GetGeometry().GetScale(), 1.5);
    auto* button = window.findChild<QToolButton*>(QStringLiteral("displayModeButton"));
    QVERIFY(button != nullptr);
    QCOMPARE(button->text(), QStringLiteral("Custom Scale (150%)"));

    QTest::keyClick(Preview(window), Qt::Key_Equal, Qt::ControlModifier);
    QCOMPARE(settings_->GetPreviewCustomScale(), 200);
    QCOMPARE(button->text(), QStringLiteral("Custom Scale (200%)"));
    QTRY_COMPARE(SavedSettings()->GetPreviewCustomScale(), 200);

    // From the settings dialog: at once.
    settings_->SetPreviewCustomScale(75);
    window.ApplySettings();
    QCOMPARE(Preview(window)->GetGeometry().GetScale(), 0.75);
}

void TestMainWindow::previewSettings_interpolation_isAppliedToThePages()
{
    // docs/milestones/M11-interpolation.md: at start and once changed in the
    // settings.
    settings_->SetPreviewInterpolation(Interpolation::Lanczos);
    MainWindow window(*settings_, paths_);
    EnterPreviewAt(window, 2);
    QCOMPARE(Preview(window)->GetInterpolation(), Interpolation::Lanczos);
    QVERIFY(Action(window, "actionInterpolation4")->isChecked());
    settings_->SetPreviewInterpolation(Interpolation::NearestNeighbor);
    window.ApplySettings();
    QCOMPARE(Preview(window)->GetInterpolation(), Interpolation::NearestNeighbor);
    QVERIFY(Action(window, "actionInterpolation1")->isChecked());
}

void TestMainWindow::previewSettings_interpolationChosenInThePreview_isSavedAndNamed()
{
    // Chosen with I or the menu: the setting from then on, named in a toast.
    MainWindow window(*settings_, paths_);
    EnterPreviewAt(window, 2);
    QCOMPARE(Preview(window)->GetInterpolation(), Interpolation::Auto);  // the setting's
    QTest::keyClick(Preview(window), Qt::Key_I);
    QCOMPARE(settings_->GetPreviewInterpolation(), Interpolation::NearestNeighbor);
    QVERIFY(Toasts(window).contains(
        QStringLiteral("Scaling quality: No Smoothing: Pixels Kept (Nearest Neighbor)")));
    Action(window, "actionInterpolation3")->trigger();
    QCOMPARE(settings_->GetPreviewInterpolation(), Interpolation::Bicubic);
    QTRY_COMPARE(SavedSettings()->GetPreviewInterpolation(), Interpolation::Bicubic);
}

void TestMainWindow::previewSettings_animation_areAppliedAndThoseChosenSaved()
{
    // docs/milestones/M12-animation.md, 設定: at start and once changed in
    // the settings; chosen in the menu or with the keys, saved, and the
    // speed said.
    settings_->SetPreviewAnimationAutoplay(false);
    settings_->SetPreviewAnimationLoop(false);
    settings_->SetPreviewAnimationSpeed(0.5);
    MainWindow window(*settings_, paths_);
    EnterPreviewAt(window, 2);
    const AnimationPlayer& player = Preview(window)->GetAnimation();
    QVERIFY(!player.GetAutoplay());
    QVERIFY(!player.GetLoop());
    QCOMPARE(player.GetSpeed(), 0.5);
    QVERIFY(!Action(window, "actionAnimationAutoplay")->isChecked());
    QVERIFY(!Action(window, "actionAnimationLoop")->isChecked());
    QVERIFY(Action(window, "actionAnimationSpeed1")->isChecked());

    settings_->SetPreviewAnimationLoop(true);
    settings_->SetPreviewAnimationSpeed(2.0);
    window.ApplySettings();
    QVERIFY(player.GetLoop());
    QCOMPARE(player.GetSpeed(), 2.0);
    QVERIFY(Action(window, "actionAnimationSpeed7")->isChecked());

    Action(window, "actionAnimationAutoplay")->trigger();
    QVERIFY(settings_->GetPreviewAnimationAutoplay());
    QTest::keyClick(Preview(window), Qt::Key_BracketRight);  // on any page
    QCOMPARE(settings_->GetPreviewAnimationSpeed(), 2.25);
    QVERIFY(Toasts(window).contains(QStringLiteral("Playback speed: 2.25\u00D7")));
    QTRY_COMPARE(SavedSettings()->GetPreviewAnimationSpeed(), 2.25);
    QVERIFY(SavedSettings()->GetPreviewAnimationAutoplay());
    QVERIFY(SavedSettings()->GetPreviewAnimationLoop());
}

void TestMainWindow::previewSettings_animationFramesAtOnce_followTheSettingWithinTheThreads()
{
    // animation_frames_at_once (docs/milestones/M12-animation.md, 同時解碼):
    // at start and once changed; never more than the decoding threads;
    // automatic for a third of the processors.
    settings_->SetThreadCount(4);
    settings_->SetPreviewAnimationFramesAtOnce(2);
    MainWindow window(*settings_, paths_);
    const AnimationPlayer& player = Preview(window)->GetAnimation();
    QCOMPARE(player.GetFramesAtOnce(), 2);
    settings_->SetPreviewAnimationFramesAtOnce(8);
    window.ApplySettings();
    QCOMPARE(player.GetFramesAtOnce(), 4);
    settings_->SetPreviewAnimationFramesAtOnce(0);
    settings_->SetThreadCount(6);
    window.ApplySettings();
    QCOMPARE(player.GetFramesAtOnce(),
             AnimationPlayer::FramesAtOnceFor(0, QThread::idealThreadCount(), 6));
}

void TestMainWindow::previewSettings_animationTooSlow_isAppliedAtStartAndOnceChanged()
{
    // animation_too_slow (docs/milestones/M12-animation.md, 解碼跟不上時):
    // "stop" by default.
    MainWindow window(*settings_, paths_);
    const AnimationPlayer& player = Preview(window)->GetAnimation();
    QVERIFY(player.GetStopWhenTooSlow());
    settings_->SetPreviewAnimationStopWhenTooSlow(false);
    window.ApplySettings();
    QVERIFY(!player.GetStopWhenTooSlow());
}

void TestMainWindow::sortMenu_savedOrder_isCheckedAndChangesOrder()
{
    settings_->SetSortOptions(SortOptions{SortKey::Size, false});
    MainWindow window(*settings_, paths_);
    QVERIFY(Action(window, "actionSortBySize")->isChecked());
    QVERIFY(!Action(window, "actionSortDescending")->isChecked());
    NavigateAndWait(window, Data(QStringLiteral("作品A")));
    QListView* list = List(window);
    // By size: the folder, the archive, then 002.jpg (100), notes.txt (10)... smallest first
    QCOMPARE(list->model()->index(2, 0).data().toString(), QStringLiteral("notes.txt"));

    Action(window, "actionSortByName")->trigger();
    QCOMPARE(settings_->GetSortOptions(), SortOptions{});
    QCOMPARE(list->model()->index(2, 0).data().toString(), QStringLiteral("001.jpg"));

    Action(window, "actionSortDescending")->trigger();
    QCOMPARE(settings_->GetSortOptions(), (SortOptions{SortKey::Name, true}));
    QCOMPARE(list->model()->index(2, 0).data().toString(), QStringLiteral("notes.txt"));
    QCOMPARE(list->model()->index(4, 0).data().toString(), QStringLiteral("001.jpg"));
}

// viewer.sort.natural (docs/milestones/M29-search-covers-sort.md, 設計重點
// 5): checked at first; off, names compare character by character, saved at
// once.
void TestMainWindow::sortMenu_numbersByValueOff_sortsCharacterByCharacter()
{
    QVERIFY(QDir(data_->path()).mkpath(QStringLiteral("數字")));
    for (const char* name : {"1.jpg", "2.jpg", "10.jpg"}) {
        CreateFile(Data(QStringLiteral("數字/") + QLatin1String(name)));
    }
    MainWindow window(*settings_, paths_);
    QAction* natural = Action(window, "actionSortNumbersByValue");
    QCOMPARE(natural->text(), QStringLiteral("Na&tural Sort"));  // named so since M29-11
    QVERIFY(natural->isCheckable());
    QVERIFY(natural->isChecked());
    NavigateAndWait(window, Data(QStringLiteral("數字")));
    QListView* list = List(window);
    const auto names = [list] {
        QStringList shown;
        for (int row = 0; row < list->model()->rowCount(); ++row) {
            shown << list->model()->index(row, 0).data().toString();
        }
        return shown;
    };
    QCOMPARE(names(), (QStringList{QStringLiteral("1.jpg"), QStringLiteral("2.jpg"),
                                   QStringLiteral("10.jpg")}));

    natural->trigger();
    QCOMPARE(names(), (QStringList{QStringLiteral("1.jpg"), QStringLiteral("10.jpg"),
                                   QStringLiteral("2.jpg")}));
    QVERIFY(!settings_->GetSortOptions().natural);
    QTRY_VERIFY(!SavedSettings()->GetSortOptions().natural);
}

// docs/milestones/M29-search-covers-sort.md, M29-02: a folder of the search
// results opened, the next and previous folders are the results', the tag at
// the location field says where, and the Go menu says so.
void TestMainWindow::browseResults_folderOpened_nextAndPreviousAreTheResults()
{
    QVERIFY(QDir(data_->path()).mkpath(QStringLiteral("作品A/第3話")));
    QVERIFY(QDir(data_->path()).mkpath(QStringLiteral("作品A/x/第4話")));
    settings_->SetSearchOptions(SearchOptions{true, SearchKind::All});
    MainWindow window(*settings_, paths_);
    NavigateAndWait(window, Data(QStringLiteral("作品A")));
    auto* panel = window.findChild<ThumbnailPanel*>();
    auto* tag = window.findChild<ResultsTag*>(QStringLiteral("resultsTag"));
    QVERIFY(tag != nullptr);
    // Shown in the toolbar as its action is (the window not shown here).
    QAction* shown = Action(window, "resultsTagAction");
    QVERIFY(!shown->isVisible());
    QSignalSpy finished(&window.GetSubfolderSearch(), &SubfolderSearch::Finished);
    Action(window, "action_thumbnail_mode_search")->trigger();
    panel->SetFilterText(QStringLiteral("話"));
    QVERIFY(finished.wait());
    const auto path = [this](const char* relative) {
        return VfsPath{Data(QString::fromUtf8(relative)), QString()};
    };
    panel->SelectItems(QList<VfsPath>{path("作品A/第1話")});
    QSignalSpy ready(&window.GetNavigator(), &ContentNavigator::ItemsReady);
    panel->ActivateCurrent();
    QVERIFY(ready.wait());
    QCOMPARE(window.GetNavigator().GetLocation(), path("作品A/第1話"));
    QVERIFY(shown->isVisible());
    auto* label = tag->findChild<QToolButton*>(QStringLiteral("resultsTagButton"));
    QCOMPARE(label->text(), QStringLiteral("話 1 / 3"));
    QAction* next = panel->GetAction(KeyAction::NextFolder);
    QAction* previous = panel->GetAction(KeyAction::PreviousFolder);
    QCOMPARE(next->text(), QStringLiteral("Ne&xt Search Result"));
    QCOMPARE(previous->text(), QStringLiteral("Pre&vious Search Result"));
    QCOMPARE(Preview(window)->GetAction(KeyAction::NextFolder)->text(),
             QStringLiteral("Ne&xt Search Result"));
    next->trigger();
    QVERIFY(ready.wait());
    QCOMPARE(window.GetNavigator().GetLocation(), path("作品A/第3話"));
    QCOMPARE(label->text(), QStringLiteral("話 2 / 3"));
    next->trigger();
    QVERIFY(ready.wait());
    QCOMPARE(window.GetNavigator().GetLocation(), path("作品A/x/第4話"));
    QCOMPARE(label->text(), QStringLiteral("話 3 / 3"));
    // At their end: said so.
    next->trigger();
    QTRY_VERIFY(Toasts(window).contains(QStringLiteral("This is the last search result")));
    QCOMPARE(window.GetNavigator().GetLocation(), path("作品A/x/第4話"));
    previous->trigger();
    QVERIFY(ready.wait());
    QCOMPARE(window.GetNavigator().GetLocation(), path("作品A/第3話"));
    // Elsewhere: the folders beside, the tag gone.
    Action(window, "action_global_go_up")->trigger();
    QVERIFY(ready.wait());
    QVERIFY(!shown->isVisible());
    QCOMPARE(next->text(), QStringLiteral("Next F&older"));
    QCOMPARE(previous->text(), QStringLiteral("Pre&vious Folder"));
}

void TestMainWindow::browseResults_tagClicked_backToTheResultsTheOneLeftSelected()
{
    QVERIFY(QDir(data_->path()).mkpath(QStringLiteral("作品A/第3話")));
    settings_->SetSearchOptions(SearchOptions{true, SearchKind::All});
    MainWindow window(*settings_, paths_);
    NavigateAndWait(window, Data(QStringLiteral("作品A")));
    auto* panel = window.findChild<ThumbnailPanel*>();
    QSignalSpy finished(&window.GetSubfolderSearch(), &SubfolderSearch::Finished);
    Action(window, "action_thumbnail_mode_search")->trigger();
    panel->SetFilterText(QStringLiteral("話"));
    QVERIFY(finished.wait());
    const VfsPath first{Data(QStringLiteral("作品A/第1話")), QString()};
    const VfsPath second{Data(QStringLiteral("作品A/第3話")), QString()};
    panel->SelectItems(QList<VfsPath>{first});
    QSignalSpy ready(&window.GetNavigator(), &ContentNavigator::ItemsReady);
    panel->ActivateCurrent();
    QVERIFY(ready.wait());
    panel->GetAction(KeyAction::NextFolder)->trigger();
    QVERIFY(ready.wait());
    QCOMPARE(window.GetNavigator().GetLocation(), second);
    auto* tag = window.findChild<ResultsTag*>(QStringLiteral("resultsTag"));
    QTest::mouseClick(tag->findChild<QToolButton*>(QStringLiteral("resultsTagButton")),
                      Qt::LeftButton);
    QVERIFY(ready.wait());
    QCOMPARE(window.GetNavigator().GetLocation(),
             (VfsPath{Data(QStringLiteral("作品A")), QString()}));
    QVERIFY(panel->IsShowingSubfolderResults());
    QVERIFY(panel->IsSearchOpen());
    QTRY_COMPARE(panel->GetCurrentNode()->path, second);  // where it was
    QVERIFY(!Action(window, "resultsTagAction")->isVisible());
    QVERIFY(window.GetNavigator().CanGoForward());
}

void TestMainWindow::browseResults_tagClosed_theFoldersBesideAgain()
{
    QVERIFY(QDir(data_->path()).mkpath(QStringLiteral("作品A/第3話")));
    settings_->SetSearchOptions(SearchOptions{true, SearchKind::All});
    MainWindow window(*settings_, paths_);
    NavigateAndWait(window, Data(QStringLiteral("作品A")));
    auto* panel = window.findChild<ThumbnailPanel*>();
    QSignalSpy finished(&window.GetSubfolderSearch(), &SubfolderSearch::Finished);
    Action(window, "action_thumbnail_mode_search")->trigger();
    panel->SetFilterText(QStringLiteral("話"));
    QVERIFY(finished.wait());
    panel->SelectItems(QList<VfsPath>{VfsPath{Data(QStringLiteral("作品A/第1話")), QString()}});
    QSignalSpy ready(&window.GetNavigator(), &ContentNavigator::ItemsReady);
    panel->ActivateCurrent();
    QVERIFY(ready.wait());
    auto* tag = window.findChild<ResultsTag*>(QStringLiteral("resultsTag"));
    QVERIFY(Action(window, "resultsTagAction")->isVisible());
    QTest::mouseClick(tag->findChild<QToolButton*>(QStringLiteral("resultsTagClose")),
                      Qt::LeftButton);
    QVERIFY(!Action(window, "resultsTagAction")->isVisible());
    QVERIFY(!window.GetNavigator().IsBrowsingResults());
    QCOMPARE(panel->GetAction(KeyAction::NextFolder)->text(), QStringLiteral("Next F&older"));
    // Beside 第1話: 第2卷.zip, not the next result.
    panel->GetAction(KeyAction::NextFolder)->trigger();
    QTRY_COMPARE(window.GetNavigator().GetLocation(),
                 (VfsPath{Data(QStringLiteral("作品A/第2卷.zip")), QString()}));
}

void TestMainWindow::browseResults_folderSearchedAlone_keptAndShownAgainComingBack()
{
    // A search of the location alone too: kept as a folder is opened from
    // it, shown again coming back.
    QVERIFY(QDir(data_->path()).mkpath(QStringLiteral("作品A/第3話")));
    settings_->SetSearchOptions(SearchOptions{false, SearchKind::All});
    MainWindow window(*settings_, paths_);
    NavigateAndWait(window, Data(QStringLiteral("作品A")));
    auto* panel = window.findChild<ThumbnailPanel*>();
    Action(window, "action_thumbnail_mode_search")->trigger();
    panel->SetFilterText(QStringLiteral("話"));
    QCOMPARE(panel->GetShownNodes().size(), 2);
    const VfsPath second{Data(QStringLiteral("作品A/第3話")), QString()};
    panel->SelectItems(QList<VfsPath>{VfsPath{Data(QStringLiteral("作品A/第1話")), QString()}});
    QSignalSpy ready(&window.GetNavigator(), &ContentNavigator::ItemsReady);
    panel->ActivateCurrent();
    QVERIFY(ready.wait());
    auto* tag = window.findChild<ResultsTag*>(QStringLiteral("resultsTag"));
    QCOMPARE(tag->findChild<QToolButton*>(QStringLiteral("resultsTagButton"))->text(),
             QStringLiteral("話 1 / 2"));
    panel->GetAction(KeyAction::NextFolder)->trigger();
    QVERIFY(ready.wait());
    QCOMPARE(window.GetNavigator().GetLocation(), second);
    Action(window, "action_global_go_back")->trigger();
    QVERIFY(ready.wait());
    Action(window, "action_global_go_back")->trigger();
    QVERIFY(ready.wait());
    QCOMPARE(window.GetNavigator().GetLocation(),
             (VfsPath{Data(QStringLiteral("作品A")), QString()}));
    QVERIFY(panel->IsSearchOpen());
    QCOMPARE(panel->GetFilterText(), QStringLiteral("話"));
    QCOMPARE(panel->GetShownNodes().size(), 2);
}

void TestMainWindow::browseResults_previewMode_nextFolderIsTheNextResult()
{
    // The pages' modes too: the next folder, and past the last page.
    CreateImages(Data(QStringLiteral("作品A/第3話")), {QStringLiteral("001.png")});
    CreateImages(Data(QStringLiteral("作品A/第5話")), {QStringLiteral("001.png")});
    settings_->SetOpenFolderMode(ViewMode::Preview);
    settings_->SetSearchOptions(SearchOptions{false, SearchKind::All});
    MainWindow window(*settings_, paths_);
    NavigateAndWait(window, Data(QStringLiteral("作品A")));
    auto* panel = window.findChild<ThumbnailPanel*>();
    Action(window, "action_thumbnail_mode_search")->trigger();
    panel->SetFilterText(QStringLiteral("話"));
    panel->SelectItems(QList<VfsPath>{VfsPath{Data(QStringLiteral("作品A/第3話")), QString()}});
    QSignalSpy ready(&window.GetNavigator(), &ContentNavigator::ItemsReady);
    panel->ActivateCurrent();
    QVERIFY(ready.wait());
    QTRY_VERIFY(window.IsPreviewMode());
    QCOMPARE(Preview(window)->GetAction(KeyAction::PreviousFolder)->text(),
             QStringLiteral("Pre&vious Search Result"));
    Preview(window)->GetAction(KeyAction::NextFolder)->trigger();
    QVERIFY(ready.wait());
    QCOMPARE(window.GetNavigator().GetLocation(),
             (VfsPath{Data(QStringLiteral("作品A/第5話")), QString()}));
    QVERIFY(window.IsPreviewMode());
    Preview(window)->GetAction(KeyAction::NextFolder)->trigger();
    QTRY_VERIFY(
        Preview(window)->GetNotice().contains(QStringLiteral("This is the last search result")));
}

void TestMainWindow::browseResults_up_backToTheResultsFromAResultOnly()
{
    // M29-07: up (Backspace) at a folder opened from the results, or
    // browsed to, goes back to them, that one selected; from its pages,
    // first to its thumbnails; from a folder entered there, up as usual.
    CreateImages(Data(QStringLiteral("作品A/第3話/附錄")), {QStringLiteral("001.png")});
    CreateImages(Data(QStringLiteral("作品A/第3話")), {QStringLiteral("001.png")});
    settings_->SetSearchOptions(SearchOptions{true, SearchKind::All});
    MainWindow window(*settings_, paths_);
    NavigateAndWait(window, Data(QStringLiteral("作品A")));
    auto* panel = window.findChild<ThumbnailPanel*>();
    QSignalSpy finished(&window.GetSubfolderSearch(), &SubfolderSearch::Finished);
    Action(window, "action_thumbnail_mode_search")->trigger();
    panel->SetFilterText(QStringLiteral("話"));
    QVERIFY(finished.wait());
    const VfsPath first{Data(QStringLiteral("作品A/第1話")), QString()};
    const VfsPath third{Data(QStringLiteral("作品A/第3話")), QString()};
    const VfsPath location{Data(QStringLiteral("作品A")), QString()};
    panel->SelectItems(QList<VfsPath>{first});
    QSignalSpy ready(&window.GetNavigator(), &ContentNavigator::ItemsReady);
    panel->ActivateCurrent();
    QVERIFY(ready.wait());
    panel->GetAction(KeyAction::NextFolder)->trigger();
    QVERIFY(ready.wait());
    QCOMPARE(window.GetNavigator().GetLocation(), third);
    QAction* up = Action(window, "action_global_go_up");
    up->trigger();
    QVERIFY(ready.wait());
    QCOMPARE(window.GetNavigator().GetLocation(), location);
    QVERIFY(panel->IsShowingSubfolderResults());
    QTRY_COMPARE(panel->GetCurrentNode()->path, third);
    // Its pages: first its thumbnails, then the results.
    settings_->SetOpenFolderMode(ViewMode::Preview);
    window.ApplySettings();
    panel->ActivateCurrent();
    QVERIFY(ready.wait());
    QTRY_VERIFY(window.IsPreviewMode());
    up->trigger();
    QVERIFY(IsThumbnailMode(window));
    QCOMPARE(window.GetNavigator().GetLocation(), third);
    // A folder entered from there: up to it, browsing them again, then the
    // results.
    NavigateAndWait(window, Data(QStringLiteral("作品A/第3話/附錄")));
    QVERIFY(!window.GetNavigator().IsBrowsingResults());
    up->trigger();
    QVERIFY(ready.wait());
    QCOMPARE(window.GetNavigator().GetLocation(), third);
    QVERIFY(window.GetNavigator().IsBrowsingResults());
    QVERIFY(!panel->IsSearchOpen());
    up->trigger();
    QVERIFY(ready.wait());
    QCOMPARE(window.GetNavigator().GetLocation(), location);
    QVERIFY(panel->IsShowingSubfolderResults());
}

void TestMainWindow::browseResults_upWithTheirPlaceGone_upAsUsual()
{
    // Code review: browsing results whose place is no longer in the history:
    // up goes up, as before, no longer browsing them.
    MainWindow window(*settings_, paths_);
    NavigateAndWait(window, Data(QStringLiteral("作品A")));
    const VfsPath folder{Data(QStringLiteral("作品A/第1話")), QString()};
    QSignalSpy ready(&window.GetNavigator(), &ContentNavigator::ItemsReady);
    window.GetNavigator().OpenResult(999, QStringLiteral("x"), {folder}, folder);
    QVERIFY(ready.wait());
    QVERIFY(window.GetNavigator().IsBrowsingResults());
    Action(window, "action_global_go_up")->trigger();
    QVERIFY(ready.wait());
    QCOMPARE(window.GetNavigator().GetLocation(),
             (VfsPath{Data(QStringLiteral("作品A")), QString()}));
    QVERIFY(!window.GetNavigator().IsBrowsingResults());
}

void TestMainWindow::searchExclude_refreshWithAFolderSelected_searchStays()
{
    // F5 looks into the folders again: the folder selected, shown before,
    // does not close the search as one hidden by it would (code review).
    settings_->SetSearchOptions(SearchOptions{false, SearchKind::All, true});
    MainWindow window(*settings_, paths_);
    NavigateAndWait(window, Data(QStringLiteral("作品A")));
    auto* panel = window.findChild<ThumbnailPanel*>();
    Action(window, "action_thumbnail_mode_search")->trigger();
    panel->SetFilterText(QStringLiteral("第"));
    QTRY_VERIFY(!panel->IsLookingIntoFolders());
    const VfsPath folder{Data(QStringLiteral("作品A/第1話")), QString()};
    QCOMPARE(panel->GetShownNodes().size(), 2);  // 第1話, 第2卷.zip
    panel->SelectItems(QList<VfsPath>{folder});
    QSignalSpy ready(&window.GetNavigator(), &ContentNavigator::ItemsReady);
    Action(window, "action_global_refresh")->trigger();
    QVERIFY(ready.wait());
    QVERIFY(panel->IsSearchOpen());
    QCOMPARE(panel->GetFilterText(), QStringLiteral("第"));
    QCOMPARE(panel->GetShownNodes().size(), 2);
    QCOMPARE(panel->GetCurrentNode()->path, folder);
}

void TestMainWindow::searchExclude_subfolderChanged_lookedIntoAgain()
{
    // Pictures put in a folder left out by a file operation: shown once
    // looked into again (code review).
    QVERIFY(QDir(data_->path()).mkpath(QStringLiteral("作品A/第3話")));
    settings_->SetSearchOptions(SearchOptions{false, SearchKind::All, true});
    MainWindow window(*settings_, paths_);
    NavigateAndWait(window, Data(QStringLiteral("作品A")));
    auto* panel = window.findChild<ThumbnailPanel*>();
    Action(window, "action_thumbnail_mode_search")->trigger();
    panel->SetFilterText(QStringLiteral("話"));
    QTRY_VERIFY(!panel->IsLookingIntoFolders());
    QCOMPARE(panel->GetShownNodes().size(), 1);  // 第1話
    CreateFile(Data(QStringLiteral("作品A/第3話/001.jpg")));
    emit window.GetFileActions().FoldersChanged({Data(QStringLiteral("作品A/第3話"))});
    QTRY_COMPARE(panel->GetShownNodes().size(), 2);
}

// docs/milestones/M29-search-covers-sort.md, 設計重點 2.4: the results of a
// search of the subfolders counted, and where they were found.
void TestMainWindow::subfolderSearch_statusBar_saysWhereTheyWereFound()
{
    settings_->SetSearchOptions(SearchOptions{true, SearchKind::All});
    MainWindow window(*settings_, paths_);
    NavigateAndWait(window, Data(QStringLiteral("作品A")));
    auto* panel = window.findChild<ThumbnailPanel*>();
    const auto* counts = window.findChild<QLabel*>(QStringLiteral("itemCountLabel"));
    QSignalSpy finished(&window.GetSubfolderSearch(), &SubfolderSearch::Finished);
    Action(window, "action_thumbnail_mode_search")->trigger();
    QVERIFY(panel->IsSearchingSubfolders());
    panel->SetFilterText(QStringLiteral("001"));
    QCOMPARE(counts->text(), QStringLiteral("Search results: no items (searching…)"));
    QVERIFY(finished.wait());
    QCOMPARE(counts->text(),
             QStringLiteral("Search results: 2 images (in \"作品A\" and its subfolders 5 levels "
                            "down)"));
    QCOMPARE(window.GetSubfolderSearch().GetLevels(), 5);
    // Another number of levels: for the walks from then on.
    panel->CloseSearch();
    settings_->SetSearchLevels(1);
    window.ApplySettings();
    Action(window, "action_thumbnail_mode_search")->trigger();
    panel->SetFilterText(QStringLiteral("001"));
    QVERIFY(finished.wait());
    QCOMPARE(counts->text(),
             QStringLiteral("Search results: 2 images (in \"作品A\" and its subfolders 1 level "
                            "down)"));
    // No text: the location's counts.
    panel->SetFilterText(QString());
    QVERIFY(!counts->text().startsWith(QStringLiteral("Search results")));
}

void TestMainWindow::subfolderSearch_stoppedAtTheLimit_saysSoForAWhileOrUntilChanged()
{
    // 設計重點 2.3: the walk stops at a number of items (fewer here).
    settings_->SetSearchOptions(SearchOptions{true, SearchKind::All});
    MainWindow window(*settings_, paths_);
    window.GetSubfolderSearch().SetMaxItems(3);
    NavigateAndWait(window, Data(QStringLiteral("作品A")));
    auto* panel = window.findChild<ThumbnailPanel*>();
    const auto* counts = window.findChild<QLabel*>(QStringLiteral("itemCountLabel"));
    QSignalSpy finished(&window.GetSubfolderSearch(), &SubfolderSearch::Finished);
    Action(window, "action_thumbnail_mode_search")->trigger();
    panel->SetFilterText(QStringLiteral("0"));
    QVERIFY(finished.wait());
    QVERIFY(finished.first().first().toBool());
    // M29-20: the words; for a while, as the other notices.
    const QString notice = QStringLiteral(
        "This search reached its range limit, and some deeper folders were not included. Open a "
        "folder further down and search again.");
    QVERIFY(Toasts(window).contains(notice));
    QVERIFY(window.findChild<ToastStack*>()->GetRemainingMs(notice) > 0);
    QCOMPARE(counts->text(),
             QStringLiteral("Search results: 1 image (search range limit reached: only part of "
                            "folder \"作品A\" was searched)"));
    // M29-09: gone as the search's conditions change.
    window.findChild<QComboBox*>(QStringLiteral("searchKindCombo"))->setCurrentIndex(1);
    QVERIFY(!Toasts(window).contains(notice));
    // Walked again: as the search is closed, or the location changes.
    window.findChild<QComboBox*>(QStringLiteral("searchKindCombo"))->setCurrentIndex(0);
    panel->CloseSearch();
    Action(window, "action_thumbnail_mode_search")->trigger();
    panel->SetFilterText(QStringLiteral("0"));
    QVERIFY(finished.wait());
    QVERIFY(Toasts(window).contains(notice));
    panel->CloseSearch();
    QVERIFY(!Toasts(window).contains(notice));
    Action(window, "action_thumbnail_mode_search")->trigger();
    panel->SetFilterText(QStringLiteral("0"));
    QVERIFY(finished.wait());
    QVERIFY(Toasts(window).contains(notice));
    NavigateAndWait(window, Data(QStringLiteral("作品A/第1話")));
    QVERIFY(!Toasts(window).contains(notice));
}

void TestMainWindow::partlySearched_driveFolderOrArchive_namesWhatItIs()
{
    // M29-20: the status bar says what the location searched in part is.
    QCOMPARE(MainWindow::PartlySearched(VfsPath{QStringLiteral("C:/"), QString()}, false),
             QStringLiteral("search range limit reached: only part of drive \"C:\" was searched"));
    QCOMPARE(
        MainWindow::PartlySearched(VfsPath{QStringLiteral("D:/漫畫/系列"), QString()}, false),
        QStringLiteral("search range limit reached: only part of folder \"系列\" was searched"));
    QCOMPARE(
        MainWindow::PartlySearched(VfsPath{QStringLiteral("D:/漫畫/特典.cbz"), QString()}, true),
        QStringLiteral(
            "search range limit reached: only part of archive \"特典.cbz\" was searched"));
    // A folder in an archive: a folder.
    QCOMPARE(
        MainWindow::PartlySearched(
            VfsPath{QStringLiteral("D:/漫畫/特典.cbz"), QStringLiteral("卷1")}, true),
        QStringLiteral("search range limit reached: only part of folder \"卷1\" was searched"));
}

// docs/milestones/M29-search-covers-sort.md, 設計重點 2.8: opening the
// results of a search of the subfolders and coming back to them.
void TestMainWindow::subfolderSearch_folderOpened_backShowsTheResults()
{
    settings_->SetSearchOptions(SearchOptions{true, SearchKind::All});
    MainWindow window(*settings_, paths_);
    NavigateAndWait(window, Data(QStringLiteral("作品A")));
    auto* panel = window.findChild<ThumbnailPanel*>();
    QSignalSpy finished(&window.GetSubfolderSearch(), &SubfolderSearch::Finished);
    Action(window, "action_thumbnail_mode_search")->trigger();
    panel->SetFilterText(QStringLiteral("第1"));
    QVERIFY(finished.wait());
    const VfsPath folder{Data(QStringLiteral("作品A/第1話")), QString()};
    panel->SelectItems(QList<VfsPath>{folder});
    QSignalSpy ready(&window.GetNavigator(), &ContentNavigator::ItemsReady);
    panel->ActivateCurrent();
    QVERIFY(ready.wait());
    QCOMPARE(window.GetNavigator().GetLocation(), folder);
    QVERIFY(!panel->IsSearchOpen());
    Action(window, "action_global_go_back")->trigger();
    QVERIFY(ready.wait());
    QVERIFY(panel->IsShowingSubfolderResults());
    QCOMPARE(panel->GetCurrentNode()->path, folder);
}

void TestMainWindow::subfolderSearch_imageOpened_itsFoldersPagesEscBackToTheResults()
{
    // 設計重點 2.8.2, 2.8.4: the pages are its folder's, all of them; Esc
    // returns to the results, the image selected.
    CreateImages(Data(QStringLiteral("作品A/第2話")),
                 {QStringLiteral("特典.png"), QStringLiteral("002.png")});
    settings_->SetSearchOptions(SearchOptions{true, SearchKind::All});
    MainWindow window(*settings_, paths_);
    NavigateAndWait(window, Data(QStringLiteral("作品A")));
    auto* panel = window.findChild<ThumbnailPanel*>();
    QSignalSpy finished(&window.GetSubfolderSearch(), &SubfolderSearch::Finished);
    Action(window, "action_thumbnail_mode_search")->trigger();
    panel->SetFilterText(QStringLiteral("特典"));
    QVERIFY(finished.wait());
    const VfsPath image{Data(QStringLiteral("作品A/第2話/特典.png")), QString()};
    panel->SelectItems(QList<VfsPath>{image});
    panel->ActivateCurrent();
    QVERIFY(window.IsPreviewMode());
    QCOMPARE(window.GetNavigator().GetLocation(),
             (VfsPath{Data(QStringLiteral("作品A/第2話")), QString()}));
    QTRY_COMPARE(Preview(window)->GetPages().size(), 2);
    QTRY_COMPARE(Preview(window)->GetPagePath(), image);
    QSignalSpy ready(&window.GetNavigator(), &ContentNavigator::ItemsReady);
    Preview(window)->GetAction(KeyAction::LeaveMode)->trigger();  // Esc
    QVERIFY(IsThumbnailMode(window));
    QVERIFY(ready.wait());
    QCOMPARE(window.GetNavigator().GetLocation(),
             (VfsPath{Data(QStringLiteral("作品A")), QString()}));
    QVERIFY(panel->IsShowingSubfolderResults());
    QCOMPARE(panel->GetCurrentNode()->path, image);
}

void TestMainWindow::subfolderSearch_imageOpened_backToThumbnailsOfTheMenusToTheResults()
{
    // docs/milestones/M32.5-interface-structure.md, 規劃時找到的 2: Back to
    // Thumbnails of the context menus, which says Esc, as Esc: back to the
    // results, the image selected (its folder's thumbnails before).
    CreateImages(Data(QStringLiteral("作品A/第2話")),
                 {QStringLiteral("特典.png"), QStringLiteral("002.png")});
    settings_->SetSearchOptions(SearchOptions{true, SearchKind::All});
    MainWindow window(*settings_, paths_);
    NavigateAndWait(window, Data(QStringLiteral("作品A")));
    auto* panel = window.findChild<ThumbnailPanel*>();
    QSignalSpy finished(&window.GetSubfolderSearch(), &SubfolderSearch::Finished);
    Action(window, "action_thumbnail_mode_search")->trigger();
    panel->SetFilterText(QStringLiteral("特典"));
    QVERIFY(finished.wait());
    const VfsPath image{Data(QStringLiteral("作品A/第2話/特典.png")), QString()};
    panel->SelectItems(QList<VfsPath>{image});
    panel->ActivateCurrent();
    QVERIFY(window.IsPreviewMode());
    QTRY_COMPARE(Preview(window)->GetPagePath(), image);
    QSignalSpy ready(&window.GetNavigator(), &ContentNavigator::ItemsReady);
    Action(window, "actionBackToThumbnails")->trigger();
    QVERIFY(IsThumbnailMode(window));
    QVERIFY(ready.wait());
    QCOMPARE(window.GetNavigator().GetLocation(),
             (VfsPath{Data(QStringLiteral("作品A")), QString()}));
    QVERIFY(panel->IsShowingSubfolderResults());
    const VfsNode* current = panel->GetCurrentNode();
    QVERIFY(current != nullptr);
    QCOMPARE(current->path, image);
}

void TestMainWindow::subfolderSearch_imageOpened_thumbnailModeToTheResults()
{
    // docs/milestones/M32.5-interface-structure.md, 規劃時找到的 2 (code
    // review): the thumbnail mode's action as Esc too, the View menu's item,
    // its key 1 and the toolbar's button: back to the results, the image
    // selected (its folder's thumbnails before). In the thumbnail mode it
    // stays where it is.
    CreateImages(Data(QStringLiteral("作品A/第2話")),
                 {QStringLiteral("特典.png"), QStringLiteral("002.png")});
    settings_->SetSearchOptions(SearchOptions{true, SearchKind::All});
    MainWindow window(*settings_, paths_);
    NavigateAndWait(window, Data(QStringLiteral("作品A")));
    auto* panel = window.findChild<ThumbnailPanel*>();
    QSignalSpy finished(&window.GetSubfolderSearch(), &SubfolderSearch::Finished);
    Action(window, "action_thumbnail_mode_search")->trigger();
    panel->SetFilterText(QStringLiteral("特典"));
    QVERIFY(finished.wait());
    const VfsPath image{Data(QStringLiteral("作品A/第2話/特典.png")), QString()};
    panel->SelectItems(QList<VfsPath>{image});
    panel->ActivateCurrent();
    QVERIFY(window.IsPreviewMode());
    QTRY_COMPARE(Preview(window)->GetPagePath(), image);
    QSignalSpy ready(&window.GetNavigator(), &ContentNavigator::ItemsReady);
    Action(window, "action_global_toggle_thumbnail_mode")->trigger();
    QVERIFY(IsThumbnailMode(window));
    QVERIFY(ready.wait());
    const VfsPath results{Data(QStringLiteral("作品A")), QString()};
    QCOMPARE(window.GetNavigator().GetLocation(), results);
    QVERIFY(panel->IsShowingSubfolderResults());
    const VfsNode* current = panel->GetCurrentNode();
    QVERIFY(current != nullptr);
    QCOMPARE(current->path, image);
    // Again in the thumbnail mode: nowhere else.
    Action(window, "action_global_toggle_thumbnail_mode")->trigger();
    QTest::qWait(100);
    QCOMPARE(window.GetNavigator().GetLocation(), results);
    QVERIFY(panel->IsShowingSubfolderResults());
}

void TestMainWindow::subfolderSearch_imageOpened_backAndUpInThePageModes()
{
    // Back (Alt+←) as Esc; up (Backspace) too (M29-07; to the thumbnails of
    // its folder before).
    CreateImages(Data(QStringLiteral("作品A/第2話")), {QStringLiteral("特典.png")});
    settings_->SetSearchOptions(SearchOptions{true, SearchKind::All});
    MainWindow window(*settings_, paths_);
    NavigateAndWait(window, Data(QStringLiteral("作品A")));
    auto* panel = window.findChild<ThumbnailPanel*>();
    QSignalSpy finished(&window.GetSubfolderSearch(), &SubfolderSearch::Finished);
    Action(window, "action_thumbnail_mode_search")->trigger();
    panel->SetFilterText(QStringLiteral("特典"));
    QVERIFY(finished.wait());
    const VfsPath image{Data(QStringLiteral("作品A/第2話/特典.png")), QString()};
    const VfsPath folder{Data(QStringLiteral("作品A/第2話")), QString()};
    QSignalSpy ready(&window.GetNavigator(), &ContentNavigator::ItemsReady);
    panel->SelectItems(QList<VfsPath>{image});
    panel->ActivateCurrent();
    QVERIFY(ready.wait());
    Action(window, "action_global_go_back")->trigger();
    QVERIFY(IsThumbnailMode(window));
    QVERIFY(ready.wait());
    QVERIFY(panel->IsShowingSubfolderResults());
    QCOMPARE(panel->GetCurrentNode()->path, image);
    // Up: back to the results as well, the image selected.
    panel->ActivateCurrent();
    QVERIFY(ready.wait());
    QVERIFY(window.IsPreviewMode());
    QCOMPARE(window.GetNavigator().GetLocation(), folder);
    Action(window, "action_global_go_up")->trigger();
    QVERIFY(IsThumbnailMode(window));
    QVERIFY(ready.wait());
    QCOMPARE(window.GetNavigator().GetLocation(),
             (VfsPath{Data(QStringLiteral("作品A")), QString()}));
    QVERIFY(panel->IsShowingSubfolderResults());
    QCOMPARE(panel->GetCurrentNode()->path, image);
}

void TestMainWindow::subfolderSearch_imageOpenedThenAnotherFolder_escToItsThumbnails()
{
    // Another folder from there (the next one): Esc as usual.
    CreateImages(Data(QStringLiteral("作品A/第2話")), {QStringLiteral("特典.png")});
    CreateImages(Data(QStringLiteral("作品A/第3話")), {QStringLiteral("001.png")});
    settings_->SetSearchOptions(SearchOptions{true, SearchKind::All});
    MainWindow window(*settings_, paths_);
    NavigateAndWait(window, Data(QStringLiteral("作品A")));
    auto* panel = window.findChild<ThumbnailPanel*>();
    QSignalSpy finished(&window.GetSubfolderSearch(), &SubfolderSearch::Finished);
    Action(window, "action_thumbnail_mode_search")->trigger();
    panel->SetFilterText(QStringLiteral("特典"));
    QVERIFY(finished.wait());
    QSignalSpy ready(&window.GetNavigator(), &ContentNavigator::ItemsReady);
    panel->SelectItems(
        QList<VfsPath>{VfsPath{Data(QStringLiteral("作品A/第2話/特典.png")), QString()}});
    panel->ActivateCurrent();
    QVERIFY(ready.wait());
    const VfsPath next{Data(QStringLiteral("作品A/第3話")), QString()};
    window.GetNavigator().Navigate(next);
    QVERIFY(ready.wait());
    Preview(window)->GetAction(KeyAction::LeaveMode)->trigger();  // Esc
    QVERIFY(IsThumbnailMode(window));
    QCOMPARE(window.GetNavigator().GetLocation(), next);
    QVERIFY(!panel->IsSearchOpen());
}

void TestMainWindow::subfolderSearch_imageInTheLocation_shownWithoutLeaving()
{
    // An image in the location itself: shown there, as from its thumbnails;
    // Esc back to the results still shown.
    CreateImages(Data(QStringLiteral("作品A")), {QStringLiteral("特典.png")});
    settings_->SetSearchOptions(SearchOptions{true, SearchKind::All});
    MainWindow window(*settings_, paths_);
    NavigateAndWait(window, Data(QStringLiteral("作品A")));
    auto* panel = window.findChild<ThumbnailPanel*>();
    QSignalSpy finished(&window.GetSubfolderSearch(), &SubfolderSearch::Finished);
    Action(window, "action_thumbnail_mode_search")->trigger();
    panel->SetFilterText(QStringLiteral("特典"));
    QVERIFY(finished.wait());
    const VfsPath image{Data(QStringLiteral("作品A/特典.png")), QString()};
    panel->SelectItems(QList<VfsPath>{image});
    panel->ActivateCurrent();
    QVERIFY(window.IsPreviewMode());
    QCOMPARE(window.GetNavigator().GetLocation(),
             (VfsPath{Data(QStringLiteral("作品A")), QString()}));
    Preview(window)->GetAction(KeyAction::LeaveMode)->trigger();  // Esc
    QVERIFY(IsThumbnailMode(window));
    QVERIFY(panel->IsShowingSubfolderResults());
    QCOMPARE(panel->GetCurrentNode()->path, image);
}

void TestMainWindow::subfolderSearch_openContainingFolder_goesThereSelectingIt()
{
    // 設計重點 2.8.5.
    settings_->SetSearchOptions(SearchOptions{true, SearchKind::All});
    MainWindow window(*settings_, paths_);
    NavigateAndWait(window, Data(QStringLiteral("作品A")));
    auto* panel = window.findChild<ThumbnailPanel*>();
    QSignalSpy finished(&window.GetSubfolderSearch(), &SubfolderSearch::Finished);
    Action(window, "action_thumbnail_mode_search")->trigger();
    panel->SetFilterText(QStringLiteral("001"));
    QVERIFY(finished.wait());
    const VfsPath deep{Data(QStringLiteral("作品A/第1話/001.jpg")), QString()};
    panel->SelectItems(QList<VfsPath>{deep});
    QSignalSpy ready(&window.GetNavigator(), &ContentNavigator::ItemsReady);
    {
        const std::unique_ptr<QMenu> menu(window.CreateContextMenu(true));
        auto* open = menu->findChild<QAction*>(QStringLiteral("actionOpenContainingFolder"));
        QVERIFY(open != nullptr);
        QCOMPARE(open->text(), QStringLiteral("Open Containing &Folder"));
        open->trigger();
    }
    QVERIFY(ready.wait());
    QCOMPARE(window.GetNavigator().GetLocation(),
             (VfsPath{Data(QStringLiteral("作品A/第1話")), QString()}));
    QCOMPARE(panel->GetCurrentNode()->path, deep);
    QVERIFY(!panel->IsSearchOpen());
    // In the location itself: the search closed, the item there.
    Action(window, "action_global_go_back")->trigger();
    QVERIFY(ready.wait());
    QVERIFY(panel->IsShowingSubfolderResults());
    const VfsPath here{Data(QStringLiteral("作品A/001.jpg")), QString()};
    panel->SelectItems(QList<VfsPath>{here});
    {
        const std::unique_ptr<QMenu> menu(window.CreateContextMenu(true));
        menu->findChild<QAction*>(QStringLiteral("actionOpenContainingFolder"))->trigger();
    }
    QVERIFY(!panel->IsSearchOpen());
    QCOMPARE(panel->GetCurrentNode()->path, here);
    // Not in the results: no such item.
    const std::unique_ptr<QMenu> menu(window.CreateContextMenu(true));
    QVERIFY(menu->findChild<QAction*>(QStringLiteral("actionOpenContainingFolder")) == nullptr);
}

void TestMainWindow::subfolderSearch_refresh_walksAgain()
{
    // F5 (設計重點 2.7): what changed elsewhere is found.
    settings_->SetSearchOptions(SearchOptions{true, SearchKind::All});
    MainWindow window(*settings_, paths_);
    NavigateAndWait(window, Data(QStringLiteral("作品A")));
    auto* panel = window.findChild<ThumbnailPanel*>();
    QSignalSpy finished(&window.GetSubfolderSearch(), &SubfolderSearch::Finished);
    Action(window, "action_thumbnail_mode_search")->trigger();
    panel->SetFilterText(QStringLiteral("001"));
    QVERIFY(finished.wait());
    QCOMPARE(panel->GetShownNodes().size(), 2);
    QVERIFY(QDir().mkpath(Data(QStringLiteral("作品A/第1話/新"))));
    CreateFile(Data(QStringLiteral("作品A/第1話/新/001.jpg")));
    Action(window, "action_global_refresh")->trigger();
    QVERIFY(finished.wait());
    QTRY_COMPARE(panel->GetShownNodes().size(), 3);
}

void TestMainWindow::subfolderSearch_renamedInTheResults_followsSelected()
{
    // 設計重點 2.7, 2.9: the program's own file operations followed at once.
    settings_->SetSearchOptions(SearchOptions{true, SearchKind::All});
    MainWindow window(*settings_, paths_);
    NavigateAndWait(window, Data(QStringLiteral("作品A")));
    ShowWithFocusInList(window);
    auto* panel = window.findChild<ThumbnailPanel*>();
    QSignalSpy finished(&window.GetSubfolderSearch(), &SubfolderSearch::Finished);
    Action(window, "action_thumbnail_mode_search")->trigger();
    panel->SetFilterText(QStringLiteral("0"));
    QVERIFY(finished.wait());
    const VfsPath deep{Data(QStringLiteral("作品A/第1話/001.jpg")), QString()};
    panel->SelectItems(QList<VfsPath>{deep});
    List(window)->setFocus();
    Action(window, "action_global_rename")->trigger();
    auto* editor = List(window)->findChild<QLineEdit*>();
    QVERIFY(editor != nullptr);
    editor->setText(QStringLiteral("010.jpg"));
    QTest::keyClick(editor, Qt::Key_Return);
    const VfsPath renamed{Data(QStringLiteral("作品A/第1話/010.jpg")), QString()};
    QTRY_VERIFY(QFileInfo::exists(renamed.host));
    QTRY_VERIFY(panel->GetCurrentNode() != nullptr && panel->GetCurrentNode()->path == renamed);
    QVERIFY(panel->IsShowingSubfolderResults());
    QStringList names;
    for (const VfsNode& node : panel->GetShownNodes()) {
        names << node.name;
    }
    QVERIFY(names.contains(QStringLiteral("010.jpg")));
    QCOMPARE(names.count(QStringLiteral("001.jpg")), 1);  // the one in 作品A
}

// docs/milestones/M29-search-covers-sort.md, 設計重點 2.6: kept when the
// program is closed, in the data folder.
void TestMainWindow::searchHistory_enterOrAResultOpened_keptForTheNextTime()
{
    {
        MainWindow window(*settings_, paths_);
        NavigateAndWait(window, Data(QStringLiteral("作品A")));
        ShowWithFocusInList(window);
        auto* panel = window.findChild<ThumbnailPanel*>();
        Action(window, "action_thumbnail_mode_search")->trigger();
        QTRY_VERIFY(panel->GetSearchField()->hasFocus());
        QTest::keyClicks(panel->GetSearchField(), QStringLiteral("jpg"));
        QTest::keyClick(panel->GetSearchField(), Qt::Key_Return);
        QCOMPARE(window.GetSearchHistory().GetEntries(), QStringList{QStringLiteral("jpg")});
        panel->SetFilterText(QStringLiteral("第"));
        panel->ActivateCurrent();  // a result opened
        QCOMPARE(window.GetSearchHistory().GetEntries(),
                 (QStringList{QStringLiteral("第"), QStringLiteral("jpg")}));
    }
    // Written when the window went; Up in the bar the next time.
    QVERIFY(QFileInfo::exists(
        QDir(paths_.GetDataDir()).filePath(QStringLiteral("search_history.json"))));
    MainWindow window(*settings_, paths_);
    NavigateAndWait(window, Data(QStringLiteral("作品A")));
    ShowWithFocusInList(window);
    auto* panel = window.findChild<ThumbnailPanel*>();
    Action(window, "action_thumbnail_mode_search")->trigger();
    QTRY_VERIFY(panel->GetSearchField()->hasFocus());
    QTest::keyClick(panel->GetSearchField(), Qt::Key_Up);
    QCOMPARE(panel->GetFilterText(), QStringLiteral("第"));
    QTest::keyClick(panel->GetSearchField(), Qt::Key_Up);
    QCOMPARE(panel->GetFilterText(), QStringLiteral("jpg"));
}

// docs/milestones/M29-search-covers-sort.md, 設計重點 2.5 (圖 4).
void TestMainWindow::groupMenu_viewAndContextMenus_onlyForTheResults()
{
    settings_->SetSearchOptions(SearchOptions{true, SearchKind::All});
    MainWindow window(*settings_, paths_);
    NavigateAndWait(window, Data(QStringLiteral("作品A")));
    // Under Sort By, in the View menu and the empty space's menu.
    auto* view = window.findChild<QMenu*>(QStringLiteral("menuView"));
    const QList<QAction*> items = view->actions();
    const auto sort = std::find_if(items.cbegin(), items.cend(), [](const QAction* action) {
        return action->menu() != nullptr &&
               action->menu()->objectName() == QLatin1String("menuSort");
    });
    QVERIFY(sort != items.cend());
    QMenu* group = (*(sort + 1))->menu();
    QVERIFY(group != nullptr);
    QCOMPARE(group->objectName(), QStringLiteral("menuGroup"));
    // M29-05: the path, then the reverse order; expanding and collapsing
    // beside, between lines.
    const auto names_of = [](const QList<QAction*>& actions) {
        QStringList names;
        for (const QAction* action : actions) {
            names << (action->isSeparator()       ? QStringLiteral("|")
                      : action->menu() != nullptr ? action->menu()->objectName()
                                                  : action->objectName());
        }
        return names;
    };
    QCOMPARE(names_of(group->actions()),
             (QStringList{"actionGroupByFolder", "|", "actionGroupDescending"}));
    QCOMPARE(Action(window, "actionGroupByFolder")->text(), QStringLiteral("&Path"));
    const QStringList view_names = names_of(items);
    const qsizetype at = view_names.indexOf(QStringLiteral("menuGroup"));
    QCOMPARE(view_names.mid(at, 5),
             (QStringList{"menuGroup", "|", "action_thumbnail_mode_expand_all_groups",
                          "action_thumbnail_mode_collapse_all_groups", "|"}));
    const auto context_menu = [&window, &names_of] {
        const std::unique_ptr<QMenu> menu(window.CreateContextMenu(false));
        return names_of(menu->actions());
    };
    {
        // Not the results (M29-18): none of them, in either menu.
        const QStringList menu = context_menu();
        QVERIFY(!menu.contains(QStringLiteral("menuGroup")));
        QVERIFY(!menu.contains(QStringLiteral("action_thumbnail_mode_expand_all_groups")));
    }
    QAction* by_folder = Action(window, "actionGroupByFolder");
    QAction* expand = Action(window, "action_thumbnail_mode_expand_all_groups");
    QVERIFY(by_folder->isChecked());  // the default
    QVERIFY(!group->menuAction()->isVisible());
    QVERIFY(!expand->isVisible());
    QVERIFY(!expand->isEnabled());
    auto* panel = window.findChild<ThumbnailPanel*>();
    QSignalSpy finished(&window.GetSubfolderSearch(), &SubfolderSearch::Finished);
    Action(window, "action_thumbnail_mode_search")->trigger();
    panel->SetFilterText(QStringLiteral("001"));
    QVERIFY(finished.wait());
    QVERIFY(group->menuAction()->isVisible());
    QVERIFY(by_folder->isEnabled());
    QVERIFY(Action(window, "actionGroupDescending")->isEnabled());
    QVERIFY(expand->isVisible());
    QVERIFY(expand->isEnabled());
    QVERIFY(panel->IsGrouped());
    {
        // Grouped: beside Group By, between lines.
        const QStringList menu = context_menu();
        const qsizetype group_at = menu.indexOf(QStringLiteral("menuGroup"));
        QCOMPARE(menu.mid(group_at, 5),
                 (QStringList{"menuGroup", "|", "action_thumbnail_mode_expand_all_groups",
                              "action_thumbnail_mode_collapse_all_groups", "|"}));
    }
    // Not grouped (M29-18): Group By only, in both menus.
    by_folder->trigger();
    QVERIFY(!panel->IsGrouped());
    QVERIFY(group->menuAction()->isVisible());
    QVERIFY(!expand->isVisible());
    {
        const QStringList menu = context_menu();
        QVERIFY(menu.contains(QStringLiteral("menuGroup")));
        QVERIFY(!menu.contains(QStringLiteral("action_thumbnail_mode_expand_all_groups")));
    }
    by_folder->trigger();  // grouped again
    QVERIFY(expand->isVisible());
    panel->CloseSearch();
    QVERIFY(!group->menuAction()->isVisible());
    QVERIFY(!by_folder->isEnabled());
    QVERIFY(!expand->isVisible());
    QVERIFY(!expand->isEnabled());
}

void TestMainWindow::groupMenu_toggled_groupsTheResultsAndIsSaved()
{
    settings_->SetSearchOptions(SearchOptions{true, SearchKind::All});
    {
        MainWindow window(*settings_, paths_);
        NavigateAndWait(window, Data(QStringLiteral("作品A")));
        auto* panel = window.findChild<ThumbnailPanel*>();
        QSignalSpy finished(&window.GetSubfolderSearch(), &SubfolderSearch::Finished);
        Action(window, "action_thumbnail_mode_search")->trigger();
        panel->SetFilterText(QStringLiteral("001"));
        QVERIFY(finished.wait());
        QCOMPARE(panel->GetGroupCount(), 2);  // 作品A, 第1話
        Action(window, "actionGroupDescending")->trigger();
        QCOMPARE(panel->GetGroupFolder(0),
                 (VfsPath{Data(QStringLiteral("作品A/第1話")), QString()}));
        Action(window, "actionGroupByFolder")->trigger();
        QVERIFY(!panel->IsGrouped());
        QVERIFY(!Action(window, "actionGroupDescending")->isEnabled());  // not grouped
        QCOMPARE(settings_->GetSearchGrouping(), (SearchGrouping{false, true}));
        QTRY_COMPARE(SavedSettings()->GetSearchGrouping(), (SearchGrouping{false, true}));
    }
    MainWindow window(*settings_, paths_);
    QVERIFY(!Action(window, "actionGroupByFolder")->isChecked());
    QVERIFY(Action(window, "actionGroupDescending")->isChecked());
    QCOMPARE(window.findChild<ThumbnailPanel*>()->GetSearchGrouping(),
             (SearchGrouping{false, true}));
}

// viewer.search (docs/milestones/M29-search-covers-sort.md, 設計重點 2.1,
// M29-01): the search bar's conditions saved as they change, and shown again.
void TestMainWindow::searchOptions_toggled_savedAndShownAgain()
{
    {
        MainWindow window(*settings_, paths_);
        NavigateAndWait(window, Data(QStringLiteral("作品A")));
        Action(window, "action_thumbnail_mode_search")->trigger();
        auto* kind = window.findChild<QComboBox*>(QStringLiteral("searchKindCombo"));
        QVERIFY(kind != nullptr);
        // The folders without images first: not for the images only.
        window.findChild<QCheckBox*>(QStringLiteral("searchExcludeCheck"))->click();
        kind->setCurrentIndex(1);
        QCOMPARE(settings_->GetSearchOptions(), (SearchOptions{false, SearchKind::Images, true}));
        QTRY_COMPARE(SavedSettings()->GetSearchOptions(),
                     (SearchOptions{false, SearchKind::Images, true}));
    }
    MainWindow window(*settings_, paths_);
    QCOMPARE(window.findChild<QComboBox*>(QStringLiteral("searchKindCombo"))->currentIndex(), 1);
    QVERIFY(window.findChild<QCheckBox*>(QStringLiteral("searchExcludeCheck"))->isChecked());
}

// viewer.search.show_conditions (M29-01): the conditions shown or not,
// saved, and so the next time.
void TestMainWindow::searchConditions_shown_savedAndShownAgain()
{
    {
        MainWindow window(*settings_, paths_);
        NavigateAndWait(window, Data(QStringLiteral("作品A")));
        Action(window, "action_thumbnail_mode_search")->trigger();
        QTest::mouseClick(window.findChild<QToolButton*>(QStringLiteral("searchConditionsButton")),
                          Qt::LeftButton);
        QVERIFY(settings_->GetShowSearchConditions());
        QTRY_VERIFY(SavedSettings()->GetShowSearchConditions());
    }
    MainWindow window(*settings_, paths_);
    NavigateAndWait(window, Data(QStringLiteral("作品A")));
    Action(window, "action_thumbnail_mode_search")->trigger();
    QVERIFY(window.findChild<ThumbnailPanel*>()->IsShowingSearchConditions());
    QVERIFY(!window.findChild<QWidget*>(QStringLiteral("searchConditions"))->isHidden());
}

// M29-01: the folders matched looked into for whether they hold images of
// their own; meanwhile the status bar says the search goes on.
void TestMainWindow::searchExclude_whileLookingIntoFolders_statusSaysSearching()
{
    QVERIFY(QDir(data_->path()).mkpath(QStringLiteral("作品A/第3卷")));  // no images
    settings_->SetSearchOptions(SearchOptions{false, SearchKind::All, true});
    MainWindow window(*settings_, paths_);
    NavigateAndWait(window, Data(QStringLiteral("作品A")));
    auto* panel = window.findChild<ThumbnailPanel*>();
    const auto* counts = window.findChild<QLabel*>(QStringLiteral("itemCountLabel"));
    Action(window, "action_thumbnail_mode_search")->trigger();
    panel->SetFilterText(QStringLiteral("第"));
    QVERIFY(panel->IsLookingIntoFolders());
    QCOMPARE(counts->text(), QStringLiteral("Search results: 1 archive (searching…)"));
    QTRY_VERIFY(!panel->IsLookingIntoFolders());
    QCOMPARE(counts->text(),
             QStringLiteral("Search results: 1 folder, 1 archive (6 items in all)"));
}

// viewer.show_hidden_items (docs/milestones/M29-search-covers-sort.md, 設計
// 重點 6): listed again as it is turned on and off, the hidden ones marked.
void TestMainWindow::showHiddenItems_turnedOnAndOff_listsThemOrNot()
{
    const QString hidden = MakeHiddenFolder(Data(QStringLiteral("作品A")));
    const QString name = QFileInfo(hidden).fileName();
    MainWindow window(*settings_, paths_);
    NavigateAndWait(window, Data(QStringLiteral("作品A")));
    QListView* list = List(window);
    const auto row_of = [list, &name] {
        for (int row = 0; row < list->model()->rowCount(); ++row) {
            if (list->model()->index(row, 0).data().toString() == name) {
                return row;
            }
        }
        return -1;
    };
    QCOMPARE(row_of(), -1);

    settings_->SetShowHiddenItems(true);
    window.ApplySettings();
    QTRY_VERIFY(row_of() >= 0);
    QVERIFY(list->model()->index(row_of(), 0).data(ThumbnailModel::HiddenRole).toBool());

    settings_->SetShowHiddenItems(false);
    window.ApplySettings();
    QTRY_COMPARE(row_of(), -1);
}

// Opened by its path (from File Explorer, the command line) while the hidden
// items are not shown: shown all the same, as 1.0 did (M28.5 文件的設計重點
// 13.6).
void TestMainWindow::showHiddenItemsOff_hiddenImageOpened_isShown()
{
    const QString image = MakeHiddenImage(Data(QStringLiteral("作品A")));
    MainWindow window(*settings_, paths_);
    OpenAndWait(window, {image});
    QVERIFY(window.IsPreviewMode());
    QCOMPARE(Preview(window)->GetPagePath().host, image);
}

// Turned off while a hidden page is shown: the page in its place, as when it
// is deleted elsewhere (M28.5 文件的設計重點 13.5).
void TestMainWindow::showHiddenItemsTurnedOff_onAHiddenPage_showsThePageInItsPlace()
{
    settings_->SetShowHiddenItems(true);
    const QString image = MakeHiddenImage(Data(QStringLiteral("作品A")));
    MainWindow window(*settings_, paths_);
    OpenAndWait(window, {image});
    QCOMPARE(Preview(window)->GetPagePath().host, image);
    QCOMPARE(Preview(window)->GetPageIndex(), 0);

    settings_->SetShowHiddenItems(false);
    window.ApplySettings();
    QTRY_COMPARE(Preview(window)->GetPagePath().host, Data(QStringLiteral("作品A/001.jpg")));
    QCOMPARE(Preview(window)->GetPageIndex(), 0);
}

void TestMainWindow::sortMenu_changed_isSavedWithoutClosing()
{
    // M23 (the full review): a sort order chosen was saved only with other
    // settings, or as the window closed: lost when the program did not end
    // as it should.
    MainWindow window(*settings_, paths_);
    NavigateAndWait(window, Data(QStringLiteral("作品A")));
    Action(window, "actionSortByModified")->trigger();
    QTRY_COMPARE(SavedSettings()->GetSortOptions(), (SortOptions{SortKey::Modified, false}));
}

void TestMainWindow::shortcuts_changedInSettings_areApplied()
{
    QFile file(paths_.GetSettingsFile());
    QVERIFY(QDir().mkpath(QFileInfo(file).absolutePath()));
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write(R"({"keyboard_shortcuts": {"global": {"go_up": "Ctrl+Up"}}})");
    file.close();
    settings_->Load();

    MainWindow window(*settings_, paths_);
    QCOMPARE(Action(window, "action_global_go_up")->shortcut(),
             QKeySequence::fromString(QStringLiteral("Ctrl+Up"), QKeySequence::PortableText));
    QCOMPARE(Action(window, "action_global_refresh")->shortcut(),
             QKeySequence::fromString(QStringLiteral("F5"), QKeySequence::PortableText));
}

void TestMainWindow::mouseSideButtons_overStatusBar_moveBackAndForward()
{
    MainWindow window(*settings_, paths_);
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    NavigateAndWait(window, Data(QStringLiteral("作品A")));
    NavigateAndWait(window, Data(QStringLiteral("作品A/第1話")));

    QSignalSpy ready(&window.GetNavigator(), &ContentNavigator::ItemsReady);
    QTest::mouseClick(window.statusBar(), Qt::XButton1);
    QVERIFY(ready.wait());
    QCOMPARE(window.GetNavigator().GetLocation().host, Data(QStringLiteral("作品A")));
    QTest::mouseClick(window.statusBar(), Qt::XButton2);
    QVERIFY(ready.wait());
    QCOMPARE(window.GetNavigator().GetLocation().host, Data(QStringLiteral("作品A/第1話")));
}

void TestMainWindow::mouseSideButtons_overListAndLocation_moveBackAndForward()
{
    // These widgets take the press themselves.
    MainWindow window(*settings_, paths_);
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    NavigateAndWait(window, Data(QStringLiteral("作品A")));
    NavigateAndWait(window, Data(QStringLiteral("作品A/第1話")));

    QSignalSpy ready(&window.GetNavigator(), &ContentNavigator::ItemsReady);
    QTest::mouseClick(List(window)->viewport(), Qt::XButton1);
    QVERIFY(ready.wait());
    QCOMPARE(window.GetNavigator().GetLocation().host, Data(QStringLiteral("作品A")));
    QTest::mouseClick(window.findChild<QLineEdit*>(QStringLiteral("locationEdit")), Qt::XButton2);
    QVERIFY(ready.wait());
    QCOMPARE(window.GetNavigator().GetLocation().host, Data(QStringLiteral("作品A/第1話")));
}

void TestMainWindow::mouse_middleButton_togglesFullScreenOnThePages()
{
    // docs/project_plan.md, 滑鼠操作 (M26): the new default, in the preview
    // and the reading mode; on the pages only.
    const QString album = Data(QStringLiteral("畫冊"));
    CreateImages(album, {QStringLiteral("001.png"), QStringLiteral("002.png")});
    MainWindow window(*settings_, paths_);
    EnterPreviewIn(window, album, 0);
    QSignalSpy toggled(Action(window, "action_global_toggle_fullscreen"), &QAction::triggered);
    QTest::mouseClick(window.statusBar(), Qt::MiddleButton);
    QCOMPARE(toggled.count(), 0);
    QWidget* page = Preview(window)->viewport();
    QTest::mouseClick(page, Qt::MiddleButton, {}, page->rect().center());
    QTRY_VERIFY(window.isFullScreen());
    QTest::mouseClick(page, Qt::MiddleButton, {}, page->rect().center());
    QTRY_VERIFY(!window.isFullScreen());

    Action(window, "action_global_toggle_reading_mode")->trigger();
    QTRY_VERIFY(window.IsReadingMode());
    QWidget* view = Reading(window)->viewport();
    QTest::mouseClick(view, Qt::MiddleButton, {}, view->rect().center());
    QTRY_VERIFY(window.isFullScreen());
    QTest::mouseClick(view, Qt::MiddleButton, {}, view->rect().center());
    QTRY_VERIFY(!window.isFullScreen());
    QCOMPARE(toggled.count(), 4);
}

void TestMainWindow::mouse_actionsSet_doneWhenTheyCanBe()
{
    // docs/project_plan.md, 滑鼠操作 (M26): an action of the mode or a global
    // one; one that cannot be used now does nothing, as its keys (going
    // forward, in the page modes).
    settings_->SetPreviewClickToTurn(false);
    settings_->SetMouseAction(KeyContext::PreviewMode, MouseInput::DoubleClick,
                              KeyAction::NextImage);
    settings_->SetMouseAction(KeyContext::PreviewMode, MouseInput::MiddleClick, std::nullopt);
    settings_->SetMouseAction(KeyContext::PreviewMode, MouseInput::RightClick,
                              KeyAction::PreviousImage);
    settings_->SetMouseAction(KeyContext::PreviewMode, MouseInput::ForwardButton,
                              KeyAction::GoForward);
    settings_->SetMouseAction(KeyContext::ReadingMode, MouseInput::RightClick,
                              KeyAction::ToggleFullscreen);
    settings_->SetMouseAction(KeyContext::ReadingMode, MouseInput::ForwardButton,
                              KeyAction::NextImage);
    const QString album = Data(QStringLiteral("畫冊"));
    CreateImages(album, {QStringLiteral("001.png"), QStringLiteral("002.png"),
                         QStringLiteral("003.png"), QStringLiteral("004.png")});
    MainWindow window(*settings_, paths_);
    EnterPreviewIn(window, album, 1);
    PreviewPanel* preview = Preview(window);
    QVERIFY(!preview->GetRightButtonOpensMenu());
    QWidget* page = preview->viewport();
    const QPoint middle = page->rect().center();
    QTest::mouseDClick(page, Qt::LeftButton, {}, middle);
    QTest::mouseRelease(page, Qt::LeftButton, {}, middle);
    QTRY_COMPARE(preview->GetPageIndex(), 2);
    QTest::mouseClick(page, Qt::RightButton, {}, middle);
    QTRY_COMPARE(preview->GetPageIndex(), 1);
    QSignalSpy full_screen(Action(window, "action_global_toggle_fullscreen"), &QAction::triggered);
    QSignalSpy forward(Action(window, "action_global_go_forward"), &QAction::triggered);
    QTest::mouseClick(page, Qt::MiddleButton, {}, middle);  // nothing
    QTest::mouseClick(page, Qt::XButton2, {}, middle);      // going forward: not here
    QCOMPARE(full_screen.count(), 0);
    QCOMPARE(forward.count(), 0);
    QVERIFY(window.IsPreviewMode());
    QCOMPARE(preview->GetPageIndex(), 1);

    Action(window, "action_global_toggle_reading_mode")->trigger();
    QTRY_VERIFY(window.IsReadingMode());
    ReadingPanel* reading = Reading(window);
    QVERIFY(!reading->GetRightButtonOpensMenu());
    QSignalSpy next(Action(window, "action_reading_mode_next_image"), &QAction::triggered);
    QWidget* view = reading->viewport();
    QTest::mouseClick(view, Qt::XButton2, {}, view->rect().center());
    QCOMPARE(next.count(), 1);
    QTest::mouseClick(view, Qt::RightButton, {}, view->rect().center());
    QTRY_VERIFY(window.isFullScreen());
    QTest::mouseClick(view, Qt::XButton1, {}, view->rect().center());  // back, the default
    QTRY_VERIFY(!window.IsReadingMode());
}

void TestMainWindow::mouse_globalAndAnimationActions_doneByTheModesView()
{
    // M26.5 (設計重點 1.8, 4.8): zooming, global, and the animation's group
    // are still each view's actions: set for a mouse input, the view of the
    // mode does them.
    settings_->SetPreviewClickToTurn(false);
    settings_->SetMouseAction(KeyContext::PreviewMode, MouseInput::RightClick, KeyAction::ZoomIn);
    settings_->SetMouseAction(KeyContext::PreviewMode, MouseInput::MiddleClick,
                              KeyAction::ToggleAnimationLoop);
    settings_->SetMouseAction(KeyContext::ReadingMode, MouseInput::RightClick, KeyAction::ZoomOut);
    settings_->SetMouseAction(KeyContext::ReadingMode, MouseInput::MiddleClick,
                              KeyAction::ToggleAnimationLoop);
    const QString album = Data(QStringLiteral("畫冊"));
    CreateImages(album, {QStringLiteral("001.png"), QStringLiteral("002.png")});
    MainWindow window(*settings_, paths_);
    EnterPreviewIn(window, album, 0);
    QWidget* page = Preview(window)->viewport();
    QSignalSpy zoom_in(Action(window, "action_preview_mode_zoom_in"), &QAction::triggered);
    QSignalSpy preview_loop(Preview(window)->GetAnimationLoopAction(), &QAction::triggered);
    QTest::mouseClick(page, Qt::RightButton, {}, page->rect().center());
    QTest::mouseClick(page, Qt::MiddleButton, {}, page->rect().center());
    QCOMPARE(zoom_in.count(), 1);
    QCOMPARE(preview_loop.count(), 1);

    Action(window, "action_global_toggle_reading_mode")->trigger();
    QTRY_VERIFY(window.IsReadingMode());
    QWidget* view = Reading(window)->viewport();
    QSignalSpy zoom_out(Action(window, "action_reading_mode_zoom_out"), &QAction::triggered);
    QSignalSpy reading_loop(Action(window, "action_reading_mode_toggle_animation_loop"),
                            &QAction::triggered);
    QTest::mouseClick(view, Qt::RightButton, {}, view->rect().center());
    QTest::mouseClick(view, Qt::MiddleButton, {}, view->rect().center());
    QCOMPARE(zoom_out.count(), 1);
    QCOMPARE(reading_loop.count(), 1);
}

void TestMainWindow::mouse_sideButtonPressedTwiceQuickly_doesItTwice()
{
    // M26: each press does its action, as the middle button; the second of
    // two quick presses comes as a double click. In the thumbnail mode too.
    settings_->SetMouseAction(KeyContext::PreviewMode, MouseInput::ForwardButton,
                              KeyAction::NextImage);
    const QString album = Data(QStringLiteral("畫冊"));
    CreateImages(album,
                 {QStringLiteral("001.png"), QStringLiteral("002.png"), QStringLiteral("003.png")});
    MainWindow window(*settings_, paths_);
    EnterPreviewIn(window, album, 0);
    QWidget* page = Preview(window)->viewport();
    QTest::mouseClick(page, Qt::XButton2);
    QTest::mouseDClick(page, Qt::XButton2);
    QTest::mouseRelease(page, Qt::XButton2);
    QTRY_COMPARE(Preview(window)->GetPageIndex(), 2);

    QTest::keyClick(Preview(window), Qt::Key_Escape);  // back to the thumbnails
    QVERIFY(!window.IsPreviewMode());
    NavigateAndWait(window, Data(QStringLiteral("作品A")));
    NavigateAndWait(window, Data(QStringLiteral("作品A/第1話")));
    QSignalSpy ready(&window.GetNavigator(), &ContentNavigator::ItemsReady);
    QTest::mouseClick(window.statusBar(), Qt::XButton1);
    QVERIFY(ready.wait());
    QCOMPARE(window.GetNavigator().GetLocation().host, Data(QStringLiteral("作品A")));
    QTest::mouseDClick(window.statusBar(), Qt::XButton1);
    QTest::mouseRelease(window.statusBar(), Qt::XButton1);
    QVERIFY(ready.wait());
    QCOMPARE(window.GetNavigator().GetLocation().host, album);
}

void TestMainWindow::openPaths_folder_showsIt()
{
    MainWindow window(*settings_, paths_);
    window.show();
    OpenAndWait(window, {QDir::toNativeSeparators(Data(QStringLiteral("作品A")))});
    QCOMPARE(window.GetNavigator().GetLocation().host, Data(QStringLiteral("作品A")));
    QVERIFY(IsShowingList(window));
}

void TestMainWindow::openPaths_image_showsItInThePreviewMode()
{
    // Its folder is listed meanwhile: back in the thumbnails, the image is
    // selected.
    MainWindow window(*settings_, paths_);
    OpenAndWait(window, {Data(QStringLiteral("作品A/002.jpg"))});
    QCOMPARE(window.GetNavigator().GetLocation().host, Data(QStringLiteral("作品A")));
    QVERIFY(window.IsPreviewMode());
    QCOMPARE(Preview(window)->GetPagePath().host, Data(QStringLiteral("作品A/002.jpg")));
    QCOMPARE(Preview(window)->GetPageIndex(), 1);
    QCOMPARE(window.findChild<QLineEdit*>(QStringLiteral("locationEdit"))->text(),
             QDir::toNativeSeparators(Data(QStringLiteral("作品A/002.jpg"))));
    Action(window, "action_global_toggle_thumbnail_mode")->trigger();
    QVERIFY(!window.IsPreviewMode());
    QCOMPARE(window.findChild<ThumbnailPanel*>()->GetCurrentNode()->name,
             QStringLiteral("002.jpg"));
}

void TestMainWindow::openPaths_folderInThePreviewMode_showsItInTheThumbnails()
{
    MainWindow window(*settings_, paths_);
    OpenAndWait(window, {Data(QStringLiteral("作品A/002.jpg"))});
    QVERIFY(window.IsPreviewMode());
    OpenAndWait(window, {Data(QStringLiteral("作品A/第1話"))});
    QVERIFY(!window.IsPreviewMode());
    QCOMPARE(window.GetNavigator().GetLocation().host, Data(QStringLiteral("作品A/第1話")));
}

void TestMainWindow::openPaths_archive_entersIt()
{
    // From the command line or dropped: as a folder, in the thumbnails (M9).
    MainWindow window(*settings_, paths_);
    OpenAndWait(window, {Data(QStringLiteral("作品A/第2卷.zip"))});
    QCOMPARE(window.GetNavigator().GetLocation(),
             (VfsPath{Data(QStringLiteral("作品A/第2卷.zip")), QString()}));
    QVERIFY(!window.IsPreviewMode());
}

void TestMainWindow::openPaths_fileInArchive_selectsItInItsFolder()
{
    // A file in an archive that is not an image: as a file on the disk, its
    // folder with the file selected (not the error of a folder).
    const QString zip = Data(QStringLiteral("第01卷.zip"));
    QFile file(zip);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write(test::WriteZip({test::ZipEntry{.name = "001.jpg", .data = "1"},
                               test::ZipEntry{.name = "第1話/readme.txt", .data = "text"}}));
    file.close();
    MainWindow window(*settings_, paths_);
    OpenAndWait(window, {zip + QStringLiteral("/第1話/readme.txt")});
    QCOMPARE(window.GetNavigator().GetLocation(), (VfsPath{zip, QStringLiteral("第1話")}));
    QVERIFY(!window.GetNavigator().GetError());
    QCOMPARE(window.GetNavigator().GetSelection(),
             std::optional(VfsPath{zip, QStringLiteral("第1話/readme.txt")}));
    QVERIFY(!window.IsPreviewMode());
}

void TestMainWindow::openPaths_archiveWithPages_listsThem()
{
    const QString zip = Data(QStringLiteral("第01卷.cbz"));
    QFile file(zip);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write(test::WriteZip({test::ZipEntry{.name = "002.jpg", .data = "2"},
                               test::ZipEntry{.name = "001.jpg", .data = "1"},
                               test::ZipEntry{.name = "第1話/003.jpg", .data = "3"}}));
    file.close();
    MainWindow window(*settings_, paths_);
    OpenAndWait(window, {zip});
    QStringList names;
    for (const VfsNode& node : window.GetNavigator().GetItems()) {
        names << node.name;
    }
    QCOMPARE(names, (QStringList{QStringLiteral("第1話"), QStringLiteral("001.jpg"),
                                 QStringLiteral("002.jpg")}));
    QVERIFY(window.windowTitle().contains(QStringLiteral("第01卷.cbz")));
    // Up: the folder it is in, with the archive selected.
    QSignalSpy ready(&window.GetNavigator(), &ContentNavigator::ItemsReady);
    QVERIFY(window.GetNavigator().GoUp());
    QVERIFY(ready.wait());
    QCOMPARE(window.findChild<ThumbnailPanel*>()->GetCurrentNode()->name,
             QStringLiteral("第01卷.cbz"));
}

void TestMainWindow::applySettings_filenameEncodingChanged_readsTheArchiveAgain()
{
    // Shift-JIS names read as Big5, then detected: the archive is opened
    // again with its names right.
    const QString zip = Data(QStringLiteral("日文.zip"));
    QFile file(zip);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write(
        test::WriteZip({test::ZipEntry{.name = QByteArray("\x95\x5C\x8E\x86.jpg"), .data = "1"}}));
    file.close();
    settings_->SetDetectFilenameEncoding(false);
    settings_->SetFallbackFilenameEncoding(FilenameDecoder::Encoding::Big5);
    MainWindow window(*settings_, paths_);
    OpenAndWait(window, {zip});
    QVERIFY(window.GetNavigator().GetItems().first().name != QStringLiteral("表紙.jpg"));

    settings_->SetDetectFilenameEncoding(true);
    QSignalSpy ready(&window.GetNavigator(), &ContentNavigator::ItemsReady);
    window.ApplySettings();
    QVERIFY(ready.wait());
    QCOMPARE(window.GetNavigator().GetItems().first().name, QStringLiteral("表紙.jpg"));
}

void TestMainWindow::applySettings_filenameEncodingChanged_pageInArchive_showsItsRoot()
{
    // In the preview mode on a page in a folder of an archive: the names, and
    // so the paths, may be others now. The archive's root in the thumbnails,
    // not a page of the root in the preview.
    const QString zip = Data(QStringLiteral("第01卷.zip"));
    QFile file(zip);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write(test::WriteZip({test::ZipEntry{.name = "001.jpg", .data = "1"},
                               test::ZipEntry{.name = "第1話/002.jpg", .data = "2"}}));
    file.close();
    // From Shift-JIS: a new settings file's is the system's (M33), which may
    // be Big5 already.
    settings_->SetFallbackFilenameEncoding(FilenameDecoder::Encoding::ShiftJis);
    MainWindow window(*settings_, paths_);
    OpenAndWait(window, {zip + QStringLiteral("/第1話/002.jpg")});
    QVERIFY(window.IsPreviewMode());

    settings_->SetFallbackFilenameEncoding(FilenameDecoder::Encoding::Big5);
    QSignalSpy ready(&window.GetNavigator(), &ContentNavigator::ItemsReady);
    window.ApplySettings();
    QVERIFY(ready.wait());
    QCOMPARE(window.GetNavigator().GetLocation(), (VfsPath{zip, QString()}));
    QVERIFY(!window.IsPreviewMode());
}

void TestMainWindow::openPaths_imageInArchive_showsItInThePreview()
{
    const QString zip = Data(QStringLiteral("第01卷.zip"));
    QFile file(zip);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write(test::WriteZip({test::ZipEntry{.name = "001.jpg", .data = "1"},
                               test::ZipEntry{.name = "002.jpg", .data = "2"}}));
    file.close();
    MainWindow window(*settings_, paths_);
    const VfsPath page{zip, QStringLiteral("002.jpg")};
    OpenAndWait(window, {page.ToDisplayString()});
    QVERIFY(window.IsPreviewMode());
    QCOMPARE(Preview(window)->GetPagePath(), page);
    QCOMPARE(window.GetNavigator().GetLocation(), (VfsPath{zip, QString()}));
}

void TestMainWindow::openPaths_missingPath_showsError()
{
    MainWindow window(*settings_, paths_);
    window.show();
    OpenAndWait(window, {Data(QStringLiteral("不存在"))});
    QCOMPARE(window.GetNavigator().GetLocation().host, Data(QStringLiteral("不存在")));
    QVERIFY(!IsShowingList(window));
    QCOMPARE(ErrorTitle(window), QStringLiteral("Cannot open this folder"));
}

void TestMainWindow::bookmarkStar_thumbnailMode_bookmarksTheFolder()
{
    // docs/milestones/M18-bookmarks.md, 圖 1: the star at the end of the
    // location field bookmarks what the field shows, on the bookmarks bar at
    // first, and shows the bubble to name it or put it in a folder.
    MainWindow window(*settings_, paths_);
    window.show();
    NavigateAndWait(window, Data(QStringLiteral("作品A")));
    QAction* star = BookmarkStar(window);
    QVERIFY(star != nullptr);
    QVERIFY(star->isEnabled());
    QVERIFY2(star->toolTip().startsWith(QStringLiteral("Bookmark This Location")),
             qPrintable(star->toolTip()));
    star->trigger();
    const BookmarkStore& bookmarks = window.GetBookmarks();
    QCOMPARE(bookmarks.GetBar().children.size(), qsizetype(1));
    const BookmarkStore::Item& item = bookmarks.GetBar().children.at(0);
    QCOMPARE(item.name, QStringLiteral("作品A"));
    QCOMPARE(item.location, (VfsPath{Data(QStringLiteral("作品A")), QString()}));
    QVERIFY(!item.page.has_value());
    QCOMPARE(CloseBookmarkBubble(window), QStringLiteral("Bookmark Added"));
    // Filled now: the bookmark is edited from it.
    QVERIFY2(star->toolTip().startsWith(QStringLiteral("Edit Bookmark")),
             qPrintable(star->toolTip()));
    // Written at once.
    QVERIFY(
        QFileInfo::exists(QDir(paths_.GetDataDir()).filePath(QStringLiteral("bookmarks.json"))));
}

void TestMainWindow::bookmarkStar_bookmarked_editsInsteadOfAddingAgain()
{
    MainWindow window(*settings_, paths_);
    window.show();
    NavigateAndWait(window, Data(QStringLiteral("作品A")));
    BookmarkStar(window)->trigger();
    CloseBookmarkBubble(window);
    BookmarkStar(window)->trigger();
    QCOMPARE(window.GetBookmarks().GetBar().children.size(), qsizetype(1));
    QCOMPARE(CloseBookmarkBubble(window), QStringLiteral("Edit Bookmark"));
}

void TestMainWindow::bookmarkStar_previewMode_bookmarksThePageAndItsMode()
{
    // The page shown, as the reading history keeps it, and the mode to open
    // it in; named after its book and the page (待確認問題 1), as
    // "name (page/pages)" (M18-13).
    MainWindow window(*settings_, paths_);
    EnterPreviewAt(window, 2);  // 001.jpg, of two pages
    BookmarkStar(window)->trigger();
    const BookmarkStore& bookmarks = window.GetBookmarks();
    QCOMPARE(bookmarks.GetBar().children.size(), qsizetype(1));
    const BookmarkStore::Item& item = bookmarks.GetBar().children.at(0);
    QCOMPARE(item.location, (VfsPath{Data(QStringLiteral("作品A")), QString()}));
    QVERIFY(item.page.has_value());
    QCOMPARE(item.page->name, QStringLiteral("001.jpg"));
    QCOMPARE(item.page->index, 0);
    QCOMPARE(item.page->mode, BookmarkStore::Mode::Preview);
    QCOMPARE(item.name, QStringLiteral("作品A (1/2)"));
    CloseBookmarkBubble(window);
    // The book itself is not bookmarked by it.
    QVERIFY(bookmarks.FindBookmark(VfsPath{Data(QStringLiteral("作品A")), QString()},
                                   std::nullopt) == nullptr);
}

void TestMainWindow::bookmarkStar_lastFolderChosen_putsTheBookmarkThere()
{
    // 待確認問題 5: in the folder chosen last.
    MainWindow window(*settings_, paths_);
    window.show();
    BookmarkStore& bookmarks = window.GetBookmarks();
    const BookmarkStore::Id folder =
        bookmarks.AddFolder(QStringLiteral("連載中"), BookmarkStore::kBar);
    bookmarks.SetLastFolder(folder);
    NavigateAndWait(window, Data(QStringLiteral("作品A")));
    BookmarkStar(window)->trigger();
    CloseBookmarkBubble(window);
    QCOMPARE(bookmarks.Find(folder)->children.size(), qsizetype(1));
    QCOMPARE(bookmarks.GetBar().children.size(), qsizetype(1));  // the folder alone
}

void TestMainWindow::addBookmark_ctrlD_isTheStar()
{
    // As a browser: Ctrl+D (docs/milestones/M18-bookmarks.md, 快速鍵).
    MainWindow window(*settings_, paths_);
    NavigateAndWait(window, Data(QStringLiteral("作品A")));
    ShowWithFocusInList(window);
    const QAction* action =
        window.findChild<QAction*>(QStringLiteral("action_global_add_bookmark"));
    QCOMPARE(action->shortcut(), QKeySequence(QStringLiteral("Ctrl+D")));
    QTest::keyClick(List(window), Qt::Key_D, Qt::ControlModifier);
    QCOMPARE(window.GetBookmarks().GetBar().children.size(), qsizetype(1));
    QCOMPARE(CloseBookmarkBubble(window), QStringLiteral("Bookmark Added"));
}

void TestMainWindow::bookmarkStar_noLocation_isDisabled()
{
    // The prompt to open something: nothing to bookmark.
    MainWindow window(*settings_, paths_);
    window.show();
    QVERIFY(!BookmarkStar(window)->isEnabled());
    QVERIFY(!window.findChild<QAction*>(QStringLiteral("action_global_add_bookmark"))->isEnabled());
}

void TestMainWindow::bookmarksBar_default_isHiddenAndShownBelowTheToolbar()
{
    // docs/milestones/M18-bookmarks.md, 圖 2 and 待確認問題 2: below the
    // toolbar, hidden at first (M18-08); Ctrl+Shift+B, as a browser.
    MainWindow window(*settings_, paths_);
    window.show();
    const QToolBar* bar = BookmarksToolBar(window);
    QVERIFY(bar != nullptr);
    QAction* show =
        window.findChild<QAction*>(QStringLiteral("action_global_toggle_bookmarks_bar"));
    QVERIFY(!bar->isVisible());
    QVERIFY(!show->isChecked());
    show->trigger();
    QTRY_VERIFY(bar->isVisible());
    const auto* navigation = window.findChild<QToolBar*>(QStringLiteral("navigationToolBar"));
    QVERIFY2(bar->geometry().top() > navigation->geometry().top(),
             qPrintable(QStringLiteral("%1, %2").arg(bar->y()).arg(navigation->y())));
    QVERIFY(bar->geometry().top() >= navigation->geometry().bottom());
    QVERIFY(show->isChecked());
    QCOMPARE(show->shortcut(), QKeySequence(QStringLiteral("Ctrl+Shift+B")));
}

void TestMainWindow::showBookmarksBar_toggled_hidesItAndRemembers()
{
    settings_->SetShowBookmarksBar(true);  // hidden at first (M18-08)
    {
        MainWindow window(*settings_, paths_);
        window.show();
        window.findChild<QAction*>(QStringLiteral("action_global_toggle_bookmarks_bar"))->trigger();
        QVERIFY(!BookmarksToolBar(window)->isVisible());
        QVERIFY(!settings_->GetShowBookmarksBar());
    }
    // Hidden when the window is made again.
    MainWindow window(*settings_, paths_);
    window.show();
    QVERIFY(!BookmarksToolBar(window)->isVisible());
    QVERIFY(!window.findChild<QAction*>(QStringLiteral("action_global_toggle_bookmarks_bar"))
                 ->isChecked());
}

void TestMainWindow::bookmarksBar_bookmarkOfAFolder_opensIt()
{
    // As 檔案 → 開啟資料夾: in the mode set for folders (the thumbnails here).
    settings_->SetShowBookmarksBar(true);  // hidden at first (M18-08)
    MainWindow window(*settings_, paths_);
    window.show();
    window.GetBookmarks().AddBookmark(QStringLiteral("作品A"),
                                      VfsPath{Data(QStringLiteral("作品A")), QString()},
                                      std::nullopt, BookmarkStore::kBar);
    QToolButton* button = FirstBookmarkButton(window);
    QVERIFY(button != nullptr);
    QTRY_VERIFY(button->isVisible());
    QSignalSpy ready(&window.GetNavigator(), &ContentNavigator::ItemsReady);
    QTest::mouseClick(button, Qt::LeftButton);
    QVERIFY(ready.wait());
    QCOMPARE(window.GetNavigator().GetLocation(),
             (VfsPath{Data(QStringLiteral("作品A")), QString()}));
    QVERIFY(IsThumbnailMode(window));
}

void TestMainWindow::bookmarksBar_bookmarkOfAPage_opensThePageInItsMode()
{
    // As a book of the reading history: its page, in the mode it was seen in.
    settings_->SetShowBookmarksBar(true);  // hidden at first (M18-08)
    const QString album = Data(QStringLiteral("畫冊"));
    CreateImages(album,
                 {QStringLiteral("001.png"), QStringLiteral("002.png"), QStringLiteral("003.png")});
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    window.show();
    window.GetBookmarks().AddBookmark(
        QStringLiteral("畫冊 2 / 3"), VfsPath{album, QString()},
        BookmarkStore::Page{QStringLiteral("002.png"), 1, BookmarkStore::Mode::Reading},
        BookmarkStore::kBar);
    QToolButton* button = FirstBookmarkButton(window);
    QTRY_VERIFY(button != nullptr && button->isVisible());
    QSignalSpy finished(&window, &MainWindow::LoadingFinished);
    QTest::mouseClick(button, Qt::LeftButton);
    QVERIFY(finished.wait());
    QVERIFY(window.IsReadingMode());
    QCOMPARE(window.GetNavigator().GetLocation(), (VfsPath{album, QString()}));
    QTRY_COMPARE(Reading(window)->GetCurrentPath().GetName(), QStringLiteral("002.png"));
}

void TestMainWindow::bookmarksBar_escWhileDraggingInThePreviewMode_cancelsTheDragOnly()
{
    // Esc is the preview mode's key of leaving, a shortcut since M26: while a
    // bookmark is dragged, it cancels the drag, as before, and the mode stays
    // (M26 code review).
    settings_->SetShowBookmarksBar(true);  // hidden at first (M18-08)
    MainWindow window(*settings_, paths_);
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    window.GetBookmarks().AddBookmark(QStringLiteral("作品A"),
                                      VfsPath{Data(QStringLiteral("作品A")), QString()},
                                      std::nullopt, BookmarkStore::kBar);
    EnterPreviewAt(window, 2);
    QToolButton* button = FirstBookmarkButton(window);
    QTRY_VERIFY(button != nullptr && button->isVisible());
    const QPoint center = button->rect().center();
    QTest::mousePress(button, Qt::LeftButton, {}, center);
    QTest::mouseMove(button, center + QPoint(QApplication::startDragDistance() + 2, 0));
    QVERIFY(QGuiApplication::overrideCursor() != nullptr);  // dragged
    QTest::keyClick(Preview(window), Qt::Key_Escape);
    QVERIFY(QGuiApplication::overrideCursor() == nullptr);  // cancelled
    QVERIFY(window.IsPreviewMode());
    QVERIFY(!window.isFullScreen());
    QTest::mouseRelease(button, Qt::LeftButton, {}, center);
    QCOMPARE(window.GetBookmarks().GetBar().children.size(), qsizetype(1));
}

void TestMainWindow::bookmarksBar_topBarsAutoHidden_hiddenAndShownWithThem()
{
    // 待確認問題 3: a part of the top bars. With them hidden in the preview
    // mode, hidden too; shown with them at the top edge.
    settings_->SetShowBookmarksBar(true);  // hidden at first (M18-08)
    settings_->SetBarMode(LayoutBar::Top, BarMode::AutoHide);
    const QString album = Data(QStringLiteral("畫冊"));
    CreateImages(album, {QStringLiteral("001.png"), QStringLiteral("002.png")});
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    EnterPreviewIn(window, album, 0);
    QTRY_VERIFY(!IsTopBarShown(window));
    QVERIFY(!BookmarksToolBar(window)->isVisible());
    QTest::mouseMove(Preview(window)->viewport(), QPoint(400, 2));
    QTRY_VERIFY(IsTopBarShown(window));
    QVERIFY(BookmarksToolBar(window)->isVisible());
    // Hidden again with them; the mouse left where the other tests do not
    // move it to (a move to where it is is no move).
    QTest::mouseMove(Preview(window)->viewport(), QPoint(400, 300));
    QTRY_VERIFY(!IsTopBarShown(window));
    QVERIFY(!BookmarksToolBar(window)->isVisible());
}

void TestMainWindow::destroy_withBookmarks_theBarGoesBeforeTheBookmarks()
{
    // As it is deleted, the bar may be told its style changed and list the
    // bookmarks again: deleted while they are whole. Deleted after them, the
    // program crashed as it ended (found in M18).
    QStringList order;
    {
        MainWindow window(*settings_, paths_);
        window.show();
        window.GetBookmarks().AddBookmark(QStringLiteral("作品A"),
                                          VfsPath{Data(QStringLiteral("作品A")), QString()},
                                          std::nullopt, BookmarkStore::kBar);
        connect(&window.GetBookmarks(), &QObject::destroyed, this,
                [&order] { order << QStringLiteral("bookmarks"); });
        connect(window.findChild<BookmarkBar*>(), &QObject::destroyed, this,
                [&order] { order << QStringLiteral("bar"); });
    }
    QCOMPARE(order, (QStringList{QStringLiteral("bar"), QStringLiteral("bookmarks")}));
}

void TestMainWindow::bookmarksMenu_opened_hasItsActionsThenTheBookmarks()
{
    // docs/milestones/M18-bookmarks.md, 圖 3: bookmarking, the bar, then
    // every bookmark, folders as submenus; with the bar hidden too.
    settings_->SetShowBookmarksBar(false);
    MainWindow window(*settings_, paths_);
    BookmarkStore& bookmarks = window.GetBookmarks();
    bookmarks.AddBookmark(QStringLiteral("作品A"),
                          VfsPath{Data(QStringLiteral("作品A")), QString()}, std::nullopt,
                          BookmarkStore::kBar);
    const BookmarkStore::Id folder =
        bookmarks.AddFolder(QStringLiteral("連載中"), BookmarkStore::kBar);
    bookmarks.AddBookmark(QStringLiteral("第2卷"),
                          VfsPath{Data(QStringLiteral("作品A/第2卷.zip")), QString()}, std::nullopt,
                          folder);
    const QMenu* menu = OpenBookmarksMenu(window);
    QVERIFY(menu != nullptr);
    QCOMPARE(menu->title(), QStringLiteral("&Bookmarks"));
    QCOMPARE(TextsOf(menu),
             (QStringList{QStringLiteral("&Bookmark This Location…"),
                          QStringLiteral("Bookmark &Manager…"), QStringLiteral("Boo&kmarks Bar"),
                          QStringLiteral("-"), QStringLiteral("作品A"), QStringLiteral("連載中")}));
    const QMenu* submenu = menu->actions().last()->menu();
    QVERIFY(submenu != nullptr);
    QCOMPARE(TextsOf(submenu), QStringList{QStringLiteral("第2卷")});
    // After the reading history, before the help.
    const QList<QAction*> bar = window.menuBar()->actions();
    const qsizetype at = bar.indexOf(menu->menuAction());
    QVERIFY(at > 0 && at + 1 < bar.size());
    QCOMPARE(bar.at(at - 1)->menu()->objectName(), QStringLiteral("menuHistory"));
    QCOMPARE(bar.at(at + 1)->menu()->objectName(), QStringLiteral("menuHelp"));
}

void TestMainWindow::bookmarksMenu_noBookmarks_hasItsActionsOnly()
{
    MainWindow window(*settings_, paths_);
    QCOMPARE(TextsOf(OpenBookmarksMenu(window)),
             (QStringList{QStringLiteral("&Bookmark This Location…"),
                          QStringLiteral("Bookmark &Manager…"), QStringLiteral("Boo&kmarks Bar")}));
}

void TestMainWindow::bookmarksMenu_bookmark_opensIt()
{
    MainWindow window(*settings_, paths_);
    window.show();
    window.GetBookmarks().AddBookmark(QStringLiteral("作品A"),
                                      VfsPath{Data(QStringLiteral("作品A")), QString()},
                                      std::nullopt, BookmarkStore::kBar);
    QMenu* menu = OpenBookmarksMenu(window);
    QSignalSpy ready(&window.GetNavigator(), &ContentNavigator::ItemsReady);
    menu->actions().last()->trigger();
    QVERIFY(ready.wait());
    QCOMPARE(window.GetNavigator().GetLocation(),
             (VfsPath{Data(QStringLiteral("作品A")), QString()}));
}

void TestMainWindow::menus_everyMode_lettersEachOnce()
{
    // R3-U01 (M31.5): a letter twice in a menu moves between the items that
    // have it and runs neither: the File menu's "Open File" and Linux's "Show
    // in File Manager", the View menu's "Reading Mode" and "Refresh", the
    // preview's context menu's "Previous Folder" and "Display Mode", and
    // more. Each letter once among what a menu shows, in every mode, in its
    // submenus and in the context menus; on an animation's page and on an
    // archive (the encodings of its names) too.
    const QString folder = dir_->filePath(QStringLiteral("letters"));
    QVERIFY(QDir().mkpath(folder + QStringLiteral("/卷")));
    CreateAnimation(folder);
    MainWindow window(*settings_, paths_);
    window.resize(900, 600);
    window.SetFolderTreeRoots({{VfsPath{dir_->path(), QString()}, QStringLiteral("資料")}});
    QStringList repeated;
    const auto menu_bar = [&window, &repeated](const QString& mode) {
        QHash<QChar, QString> titles;
        for (QAction* action : window.menuBar()->actions()) {
            if (!action->isVisible() || action->menu() == nullptr) {
                continue;
            }
            const QChar letter = MnemonicOf(action->text());
            if (titles.contains(letter)) {
                repeated << QStringLiteral("%1 menu bar: %2 / %3")
                                .arg(mode, titles.value(letter), action->text());
            }
            titles.insert(letter, action->text());
            AddRepeatedLetters(action->menu(), mode + u' ' + action->text(), &repeated);
        }
    };
    NavigateAndWait(window, folder);
    ShowWithFocusInList(window);
    menu_bar(QStringLiteral("thumbnails"));
    List(window)->setCurrentIndex(List(window)->model()->index(0, 0));
    const std::unique_ptr<QMenu> item_menu(window.CreateContextMenu(true));
    AddRepeatedLetters(item_menu.get(), QStringLiteral("item"), &repeated);
    const std::unique_ptr<QMenu> space_menu(window.CreateContextMenu(false));
    AddRepeatedLetters(space_menu.get(), QStringLiteral("empty space"), &repeated);
    Action(window, "action_global_toggle_folder_tree")->trigger();
    const VfsPath volume{folder + QStringLiteral("/卷"), QString()};
    QTRY_VERIFY(window.GetFolderTreeModel().IndexOf(volume).isValid());
    const std::unique_ptr<QMenu> tree_menu(
        window.CreateFolderTreeMenu(window.GetFolderTreeModel().IndexOf(volume)));
    AddRepeatedLetters(tree_menu.get(), QStringLiteral("folder tree"), &repeated);
    ShowWithFocusInList(window);  // from the tree

    EnterPreviewIn(window, folder, 1);  // 001.gif, after the folder
    QVERIFY(window.IsPreviewMode());
    menu_bar(QStringLiteral("preview"));
    const std::unique_ptr<QMenu> preview_menu(window.CreatePreviewContextMenu());
    AddRepeatedLetters(preview_menu.get(), QStringLiteral("preview"), &repeated);

    QTest::keyClick(Preview(window), Qt::Key_1);  // back to the thumbnails
    QTRY_VERIFY(!window.IsPreviewMode());
    EnterReadingIn(window, folder, 1);
    menu_bar(QStringLiteral("reading"));
    const std::unique_ptr<QMenu> reading_menu(window.CreateReadingContextMenu());
    AddRepeatedLetters(reading_menu.get(), QStringLiteral("reading"), &repeated);

    const QString archives = dir_->filePath(QStringLiteral("letters-zip"));
    const QString zip = archives + QStringLiteral("/卷.zip");
    CreateZip(zip, {test::ZipEntry{.name = "001.jpg", .data = "1"}});
    QTest::keyClick(Reading(window), Qt::Key_1);  // back to the thumbnails
    QTRY_VERIFY(!window.IsReadingMode());
    NavigateAndWait(window, archives);
    List(window)->setCurrentIndex(List(window)->model()->index(0, 0));
    const std::unique_ptr<QMenu> archive_menu(window.CreateContextMenu(true));
    AddRepeatedLetters(archive_menu.get(), QStringLiteral("archive"), &repeated);
    NavigateAndWait(window, zip);
    const std::unique_ptr<QMenu> inside_menu(window.CreateContextMenu(false));
    AddRepeatedLetters(inside_menu.get(), QStringLiteral("in an archive"), &repeated);
    QVERIFY2(repeated.isEmpty(), qPrintable(u'\n' + repeated.join(u'\n')));
}

void TestMainWindow::folderTree_focused_theModesZoomAndFolderKeysWork()
{
    // R2-U158 (M31.5): zooming and the folders beside are listed with the
    // global keys, but were the panels' own: with the focus in the pinned
    // folder tree (where opening a folder with Enter leaves it) they did
    // nothing. The current mode's work there too.
    const QString series = Data(QStringLiteral("系列"));
    CreateImages(series + QStringLiteral("/Vol 1"), {QStringLiteral("001.png")});
    CreateImages(series + QStringLiteral("/Vol 2"), {QStringLiteral("001.png")});
    settings_->SetBarMode(LayoutBar::Left, BarMode::Shown);
    settings_->SetLeftPanelPinned(true);
    MainWindow window(*settings_, paths_);
    window.resize(900, 600);
    window.SetFolderTreeRoots({{VfsPath{data_->path(), QString()}, QStringLiteral("資料")}});
    NavigateAndWait(window, series + QStringLiteral("/Vol 1"));
    ShowWithFocusInList(window);
    QTest::mouseClick(FolderTreeButton(window), Qt::LeftButton);
    QTRY_VERIFY(IsTreeDrawn(window));
    auto* tree = window.findChild<QTreeView*>(QStringLiteral("folderTree"));
    QVERIFY(tree->isVisible());
    tree->setFocus();
    QTRY_VERIFY(tree->hasFocus());
    const ThumbnailPanel* panel = window.findChild<ThumbnailPanel*>();
    const int size = panel->GetThumbnailSize();
    QTest::keyClick(tree, Qt::Key_Equal, Qt::ControlModifier);
    QTRY_VERIFY(panel->GetThumbnailSize() > size);
    QTest::keyClick(tree, Qt::Key_Down, Qt::AltModifier);
    QTRY_COMPARE(window.GetNavigator().GetLocation().host, series + QStringLiteral("/Vol 2"));
}

void TestMainWindow::bookmarksMenu_letters_eachOnce()
{
    // Its own items, and the menu among the others of the menu bar.
    MainWindow window(*settings_, paths_);
    const QMenu* menu = OpenBookmarksMenu(window);
    QSet<QChar> letters;
    for (const QAction* action : menu->actions()) {
        if (!action->isSeparator()) {
            const QChar letter = MnemonicOf(action->text());
            QVERIFY2(!letter.isNull() && !letters.contains(letter), qPrintable(action->text()));
            letters.insert(letter);
        }
    }
    QSet<QChar> titles;
    for (const QAction* action : window.menuBar()->actions()) {
        const QChar letter = MnemonicOf(action->text());
        QVERIFY2(!titles.contains(letter), qPrintable(action->text()));
        titles.insert(letter);
    }
}

void TestMainWindow::bookmarksBar_contextMenu_endsWithTheManagerAndTheBar()
{
    // docs/milestones/M18-bookmarks.md, 書籤列: as in Chrome.
    settings_->SetShowBookmarksBar(true);  // hidden at first (M18-08)
    MainWindow window(*settings_, paths_);
    window.show();
    window.GetBookmarks().AddBookmark(QStringLiteral("作品A"),
                                      VfsPath{Data(QStringLiteral("作品A")), QString()},
                                      std::nullopt, BookmarkStore::kBar);
    QToolButton* button = FirstBookmarkButton(window);
    QTRY_VERIFY(button != nullptr && button->isVisible());
    const QPoint at = button->rect().center();
    QContextMenuEvent event(QContextMenuEvent::Mouse, at, button->mapToGlobal(at));
    QApplication::sendEvent(button, &event);
    QMenu* menu = nullptr;
    QTRY_VERIFY((menu = qobject_cast<QMenu*>(QApplication::activePopupWidget())) != nullptr);
    QCOMPARE(menu->objectName(), QStringLiteral("bookmarkBarMenu"));
    const QList<QAction*> actions = menu->actions();
    QVERIFY(actions.size() > 2);
    QCOMPARE(actions.at(actions.size() - 2), Action(window, "action_global_bookmark_manager"));
    QCOMPARE(actions.last(), Action(window, "action_global_toggle_bookmarks_bar"));
    menu->close();
    QTRY_VERIFY(QApplication::activePopupWidget() == nullptr);
}

void TestMainWindow::bookmarksMenu_rightClickABookmark_itsContextMenu()
{
    // As on the bar; not on the menu's own actions.
    MainWindow window(*settings_, paths_);
    window.show();
    window.GetBookmarks().AddBookmark(QStringLiteral("作品A"),
                                      VfsPath{Data(QStringLiteral("作品A")), QString()},
                                      std::nullopt, BookmarkStore::kBar);
    QMenu* bookmarks = OpenBookmarksMenu(window);
    bookmarks->adjustSize();
    const auto right_click = [bookmarks](QAction* action) {
        const QPoint at = bookmarks->actionGeometry(action).center();
        QContextMenuEvent event(QContextMenuEvent::Mouse, at, bookmarks->mapToGlobal(at));
        QApplication::sendEvent(bookmarks, &event);
    };
    // The menu's own actions: none (it would open in sendEvent()).
    right_click(Action(window, "action_global_add_bookmark"));
    QVERIFY(QApplication::activePopupWidget() == nullptr);
    right_click(bookmarks->actions().last());
    QMenu* menu = nullptr;
    QTRY_VERIFY((menu = qobject_cast<QMenu*>(QApplication::activePopupWidget())) != nullptr);
    QCOMPARE(menu->objectName(), QStringLiteral("bookmarkBarMenu"));
    QCOMPARE(menu->actions().constFirst()->text(), QStringLiteral("&Open"));
    menu->close();
    QTRY_VERIFY(QApplication::activePopupWidget() == nullptr);
}

void TestMainWindow::contextMenu_onAFolderOrArchive_bookmarksIt()
{
    // docs/milestones/M18-bookmarks.md, 待確認問題 6: without opening it, in
    // the bubble; bookmarked, edited as with the star.
    MainWindow window(*settings_, paths_);
    window.show();
    NavigateAndWait(window, Data(QStringLiteral("作品A")));
    MakeCurrent(window, QStringLiteral("第1話"));
    {
        const std::unique_ptr<QMenu> menu(window.CreateContextMenu(true));
        QAction* bookmark = menu->findChild<QAction*>(QStringLiteral("actionBookmarkItem"));
        QVERIFY(bookmark != nullptr);
        QCOMPARE(bookmark->text(), QStringLiteral("&Add Bookmark…"));
        // With the actions of where it is: after Show in Explorer.
        const QList<QAction*> actions = menu->actions();
        QCOMPARE(actions.indexOf(bookmark),
                 actions.indexOf(Action(window, "action_global_show_in_explorer")) + 1);
        bookmark->trigger();
    }
    const VfsPath episode{Data(QStringLiteral("作品A/第1話")), QString()};
    const BookmarkStore::Item* added = window.GetBookmarks().FindBookmark(episode, std::nullopt);
    QVERIFY(added != nullptr);
    QCOMPARE(added->name, QStringLiteral("第1話"));
    QCOMPARE(CloseBookmarkBubble(window), QStringLiteral("Bookmark Added"));
    // Again: edited, not added twice.
    {
        const std::unique_ptr<QMenu> menu(window.CreateContextMenu(true));
        QAction* bookmark = menu->findChild<QAction*>(QStringLiteral("actionBookmarkItem"));
        QCOMPARE(bookmark->text(), QStringLiteral("Edit Boo&kmark…"));
        bookmark->trigger();
    }
    QCOMPARE(CloseBookmarkBubble(window), QStringLiteral("Edit Bookmark"));
    QCOMPARE(window.GetBookmarks().GetBar().children.size(), qsizetype(1));
    // An archive too.
    MakeCurrent(window, QStringLiteral("第2卷.zip"));
    {
        const std::unique_ptr<QMenu> menu(window.CreateContextMenu(true));
        menu->findChild<QAction*>(QStringLiteral("actionBookmarkItem"))->trigger();
    }
    QCOMPARE(CloseBookmarkBubble(window), QStringLiteral("Bookmark Added"));
    QVERIFY(window.GetBookmarks().FindBookmark(
                VfsPath{Data(QStringLiteral("作品A/第2卷.zip")), QString()}, std::nullopt) !=
            nullptr);
}

void TestMainWindow::bookmarksBar_tabInTheThumbnails_keysStayOffTheBar()
{
    // As with the toolbar's buttons: the keys of the thumbnails would stop
    // working on a bookmark's button (the Bookmarks menu has the bookmarks
    // for the keys).
    settings_->SetShowBookmarksBar(true);  // hidden at first (M18-08)
    MainWindow window(*settings_, paths_);
    window.GetBookmarks().AddBookmark(QStringLiteral("作品A"),
                                      VfsPath{Data(QStringLiteral("作品A")), QString()},
                                      std::nullopt, BookmarkStore::kBar);
    NavigateAndWait(window, Data(QStringLiteral("作品A")));
    ShowWithFocusInList(window);
    const auto* bar = window.findChild<BookmarkBar*>();
    for (int i = 0; i < 6; ++i) {
        QTest::keyClick(QApplication::focusWidget(), Qt::Key_Tab);
        QWidget* focus = QApplication::focusWidget();
        QVERIFY2(focus == nullptr || !bar->isAncestorOf(focus), qPrintable(focus->objectName()));
    }
    for (const QToolButton* button : bar->findChildren<QToolButton*>()) {
        QCOMPARE(button->focusPolicy(), Qt::NoFocus);
    }
}

void TestMainWindow::bookmarkStar_doublePageTurnedOn_followsTheFirstOfTheSpread()
{
    // The page bookmarked is the first of the spread: the star says so for
    // it as the pairing changes, the page staying.
    const QString album = Data(QStringLiteral("雙頁"));
    CreateUprightImages(
        album, {QStringLiteral("001.png"), QStringLiteral("002.png"), QStringLiteral("003.png"),
                QStringLiteral("004.png"), QStringLiteral("005.png")});
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    EnterPreviewIn(window, album, 2);  // 003.png alone
    BookmarkStar(window)->trigger();
    QCOMPARE(CloseBookmarkBubble(window), QStringLiteral("Bookmark Added"));
    QVERIFY(BookmarkStar(window)->toolTip().startsWith(QStringLiteral("Edit Bookmark")));
    // 002.png and 003.png together (the cover alone): 002.png is not.
    Preview(window)->SetDoublePage(true);
    QTRY_VERIFY(
        BookmarkStar(window)->toolTip().startsWith(QStringLiteral("Bookmark This Location")));
    QCOMPARE(Preview(window)->GetSpreadPages(), (QList<int>{1, 2}));
}

void TestMainWindow::bookmarkStar_shortcutChanged_tooltipSaysTheNewKey()
{
    MainWindow window(*settings_, paths_);
    NavigateAndWait(window, Data(QStringLiteral("作品A")));
    const QAction* star = BookmarkStar(window);
    const auto tip = [](const char* keys) {
        return QStringLiteral("Bookmark This Location (%1)")
            .arg(QKeySequence(QLatin1String(keys)).toString(QKeySequence::NativeText));
    };
    QCOMPARE(star->toolTip(), tip("Ctrl+D"));
    QVERIFY(window.GetShortcuts().SetShortcuts(KeyContext::Global, KeyAction::AddBookmark,
                                               {QKeySequence(QStringLiteral("Ctrl+J"))}));
    QCOMPARE(star->toolTip(), tip("Ctrl+J"));
    QVERIFY(window.GetShortcuts().SetShortcuts(KeyContext::Global, KeyAction::AddBookmark, {}));
    QCOMPARE(star->toolTip(), QStringLiteral("Bookmark This Location"));
}

void TestMainWindow::bookmarkStar_removedWithTheLocationTwice_takesBothAway()
{
    // M18-12: the same location twice (imported): Remove in the star's
    // bubble takes both away, as Chrome's, and the star is empty again.
    MainWindow window(*settings_, paths_);
    window.show();
    NavigateAndWait(window, Data(QStringLiteral("作品A")));
    BookmarkStore& bookmarks = window.GetBookmarks();
    const VfsPath location{Data(QStringLiteral("作品A")), QString()};
    bookmarks.AddBookmark(QStringLiteral("A1"), location, std::nullopt, BookmarkStore::kBar);
    const BookmarkStore::Id folder = bookmarks.AddFolder(QStringLiteral("F"), BookmarkStore::kBar);
    bookmarks.AddBookmark(QStringLiteral("A2"), location, std::nullopt, folder);
    QAction* star = BookmarkStar(window);
    QTRY_VERIFY(star->toolTip().startsWith(QStringLiteral("Edit Bookmark")));
    star->trigger();
    QPointer<BookmarkBubble> bubble = window.findChild<BookmarkBubble*>();
    QVERIFY(!bubble.isNull());
    QTRY_VERIFY(bubble->isVisible());
    QTest::mouseClick(bubble->findChild<QPushButton*>(QStringLiteral("bookmarkRemove")),
                      Qt::LeftButton);
    QTRY_VERIFY(bubble.isNull());
    QVERIFY(bookmarks.FindBookmark(location, std::nullopt) == nullptr);
    QCOMPARE(bookmarks.GetBar().children.size(), qsizetype(1));  // F stays
    QTRY_VERIFY(star->toolTip().startsWith(QStringLiteral("Bookmark This Location")));
}

// The middle of the thumbnail called name, in the viewport of list.
static QPoint ThumbnailCenter(const QListView* list, const QString& name)
{
    const QAbstractItemModel* model = list->model();
    for (int row = 0; row < model->rowCount(); ++row) {
        if (model->index(row, 0).data().toString() == name) {
            return list->visualRect(model->index(row, 0)).center();
        }
    }
    return {};
}

void TestMainWindow::itemDrag_ontoAFolderOfTheThumbnails_movesThemThere()
{
    // docs/milestones/M18.3-thumbnail-drag.md: dragged onto a folder of the
    // thumbnails, moved into it (as pasting what was cut), the folder then
    // selected.
    MainWindow window(*settings_, paths_);
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    NavigateAndWait(window, Data(QStringLiteral("作品A")));
    auto* list =
        window.findChild<ThumbnailPanel*>()->findChild<QListView*>(QStringLiteral("thumbnailList"));
    QWidget* viewport = list->viewport();
    const QPoint from = ThumbnailCenter(list, QStringLiteral("002.jpg"));
    const QPoint onto = ThumbnailCenter(list, QStringLiteral("第1話"));
    QVERIFY(!from.isNull() && !onto.isNull());
    QTest::mousePress(viewport, Qt::LeftButton, {}, from);
    QTest::mouseMove(viewport, from + QPoint(QApplication::startDragDistance() + 2, 0));
    QCursor::setPos(viewport->mapToGlobal(onto));  // offscreen: the widget under the mouse
    QTest::mouseMove(viewport, onto);
    QVERIFY(QGuiApplication::overrideCursor() != nullptr);
    QCOMPARE(QGuiApplication::overrideCursor()->shape(), Qt::DragMoveCursor);
    QTest::mouseRelease(viewport, Qt::LeftButton, {}, onto);
    QVERIFY(QGuiApplication::overrideCursor() == nullptr);
    QTRY_VERIFY(QFileInfo::exists(Data(QStringLiteral("作品A/第1話/002.jpg"))));
    QVERIFY(!QFileInfo::exists(Data(QStringLiteral("作品A/002.jpg"))));
    // The folder listed again, selected (002.jpg, dragged, was before).
    const auto* panel = window.findChild<ThumbnailPanel*>();
    QTRY_VERIFY(panel->GetSelectedNodes().size() == 1 &&
                panel->GetSelectedNodes().at(0).name == QStringLiteral("第1話"));
}

void TestMainWindow::itemDrag_ontoTheBookmarksBar_addsThemThere()
{
    // Onto the bookmarks bar: bookmarks added, where let go; an image's is
    // its page's, opened in the mode images open in; other files none.
    settings_->SetShowBookmarksBar(true);  // hidden at first (M18-08)
    settings_->SetOpenImageMode(ViewMode::Reading);
    MainWindow window(*settings_, paths_);
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    NavigateAndWait(window, Data(QStringLiteral("作品A")));
    auto* list =
        window.findChild<ThumbnailPanel*>()->findChild<QListView*>(QStringLiteral("thumbnailList"));
    QWidget* viewport = list->viewport();
    const QPoint folder = ThumbnailCenter(list, QStringLiteral("第1話"));
    const QPoint image = ThumbnailCenter(list, QStringLiteral("001.jpg"));
    const QPoint other = ThumbnailCenter(list, QStringLiteral("notes.txt"));
    QTest::mouseClick(viewport, Qt::LeftButton, {}, folder);
    QTest::mouseClick(viewport, Qt::LeftButton, Qt::ControlModifier, image);
    QTest::mouseClick(viewport, Qt::LeftButton, Qt::ControlModifier, other);
    QTest::mousePress(viewport, Qt::LeftButton, {}, image);
    QTest::mouseMove(viewport, image + QPoint(QApplication::startDragDistance() + 2, 0));
    auto* bar = window.findChild<BookmarkBar*>();
    QVERIFY(bar->isVisible());
    const QPoint on_bar(bar->width() / 2, bar->height() / 2);
    QTest::mouseMove(bar, on_bar);
    QTest::mouseRelease(bar, Qt::LeftButton, {}, on_bar);
    const BookmarkStore& bookmarks = window.GetBookmarks();
    QCOMPARE(bookmarks.GetBar().children.size(), qsizetype(2));
    const BookmarkStore::Item& first = bookmarks.GetBar().children.at(0);
    QCOMPARE(first.name, QStringLiteral("第1話"));
    QCOMPARE(first.location, (VfsPath{Data(QStringLiteral("作品A/第1話")), QString()}));
    QVERIFY(!first.page.has_value());
    const BookmarkStore::Item& page = bookmarks.GetBar().children.at(1);
    QCOMPARE(page.name, QStringLiteral("作品A (1/2)"));
    QCOMPARE(page.location, (VfsPath{Data(QStringLiteral("作品A")), QString()}));
    QCOMPARE(page.page, (std::optional<BookmarkStore::Page>(BookmarkStore::Page{
                            QStringLiteral("001.jpg"), 0, BookmarkStore::Mode::Reading})));
    // Nothing moved.
    QVERIFY(QFileInfo::exists(Data(QStringLiteral("作品A/001.jpg"))));
}

// The folder tree's item at path pressed and moved far enough: its drag
// started (docs/milestones/M28.5-left-bar.md, M28.5-19); then the mouse to
// onto (in the window), let go there.
static void DragTreeItem(FolderTreeView* tree, const QModelIndex& index, QWidget* over,
                         const QPoint& onto)
{
    QWidget* viewport = tree->viewport();
    const QPoint from = tree->visualRect(index).center();
    QTest::mousePress(viewport, Qt::LeftButton, {}, from);
    QTest::mouseMove(viewport, from + QPoint(QApplication::startDragDistance() + 2, 0));
    QCursor::setPos(over->mapToGlobal(onto));  // offscreen: the widget under the mouse
    QTest::mouseMove(over, onto);
}

void TestMainWindow::folderTreeDrag_ontoAFolderOfTheTree_movedAndUndone()
{
    // docs/milestones/M28.5-left-bar.md, 設計重點 9.9 (M28.5-19): a folder of
    // the tree dragged onto another (the move cursor there) is moved into it,
    // as the thumbnails' items are; the tree follows; undone, back.
    const QString series = Data(QStringLiteral("系列"));
    CreateImages(series + QStringLiteral("/第1卷"), {QStringLiteral("001.png")});
    CreateImages(series + QStringLiteral("/第2卷"), {QStringLiteral("001.png")});
    CreateImages(series + QStringLiteral("/特典"), {QStringLiteral("001.png")});
    settings_->SetLeftPanelPinned(true);
    MainWindow window(*settings_, paths_);
    window.resize(900, 600);
    window.SetFolderTreeRoots({{VfsPath{data_->path(), QString()}, QStringLiteral("資料")}});
    FolderTreeModel& model = window.GetFolderTreeModel();
    auto* tree = window.findChild<FolderTreeView*>();
    NavigateAndWait(window, series + QStringLiteral("/第1卷"));
    ShowWithFocusInList(window);
    QTest::mouseClick(FolderTreeButton(window), Qt::LeftButton);
    const VfsPath extra{series + QStringLiteral("/特典"), QString()};
    const VfsPath volume{series + QStringLiteral("/第2卷"), QString()};
    QTRY_VERIFY(model.IndexOf(extra).isValid() && model.IndexOf(volume).isValid());
    QTRY_VERIFY(IsTreeDrawn(window));
    const QPoint onto = tree->visualRect(model.IndexOf(volume)).center();
    DragTreeItem(tree, model.IndexOf(extra), tree->viewport(), onto);
    QVERIFY(QGuiApplication::overrideCursor() != nullptr);
    QCOMPARE(QGuiApplication::overrideCursor()->shape(), Qt::DragMoveCursor);
    QTest::mouseRelease(tree->viewport(), Qt::LeftButton, {}, onto);
    QVERIFY(QGuiApplication::overrideCursor() == nullptr);
    QTRY_VERIFY(QFileInfo::exists(series + QStringLiteral("/第2卷/特典/001.png")));
    QVERIFY(!QFileInfo::exists(extra.host));
    QTRY_VERIFY(!model.IndexOf(extra).isValid());
    QCOMPARE(window.GetNavigator().GetLocation().host, series + QStringLiteral("/第1卷"));
    Action(window, "action_global_undo")->trigger();
    QTRY_VERIFY(QFileInfo::exists(series + QStringLiteral("/特典/001.png")));
    QTRY_VERIFY(model.IndexOf(extra).isValid());
}

void TestMainWindow::folderTreeDrag_ontoAThumbnailsFolderFromAFloatingPanel_moved()
{
    // M28.5-19: from the panel not pinned (floating over the thumbnails)
    // onto a folder of the thumbnails: moved there; the panel stays open.
    const QString series = Data(QStringLiteral("系列"));
    for (int volume = 1; volume <= 6; ++volume) {
        CreateImages(series + QStringLiteral("/第%1卷").arg(volume), {QStringLiteral("001.png")});
    }
    const QString other = Data(QStringLiteral("其他"));
    CreateImages(other, {QStringLiteral("001.png")});
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);  // the offscreen screen's size: all of it under the mouse
    window.SetFolderTreeRoots({{VfsPath{data_->path(), QString()}, QStringLiteral("資料")}});
    FolderTreeModel& model = window.GetFolderTreeModel();
    auto* tree = window.findChild<FolderTreeView*>();
    NavigateAndWait(window, series);
    ShowWithFocusInList(window);
    QTest::mouseClick(FolderTreeButton(window), Qt::LeftButton);
    QVERIFY(PanelOf(window)->isVisible());
    QTRY_VERIFY(model.IndexOf(VfsPath{other, QString()}).isValid());
    QTRY_VERIFY(IsTreeDrawn(window));
    auto* list =
        window.findChild<ThumbnailPanel*>()->findChild<QListView*>(QStringLiteral("thumbnailList"));
    // The folder furthest right: beside the panel, not under it.
    QString volume;
    QPoint onto;
    for (int each = 1; each <= 6; ++each) {
        const QString name = QStringLiteral("第%1卷").arg(each);
        const QPoint at = ThumbnailCenter(list, name);
        if (!at.isNull() && (onto.isNull() || at.x() > onto.x())) {
            volume = name;
            onto = at;
        }
    }
    QVERIFY(!onto.isNull());
    QWidget* panel = PanelOf(window);
    QVERIFY(list->viewport()->mapTo(&window, onto).x() >
            panel->mapTo(&window, QPoint(panel->width(), 0)).x());  // not under the panel
    DragTreeItem(tree, model.IndexOf(VfsPath{other, QString()}), list->viewport(), onto);
    QCOMPARE(QGuiApplication::overrideCursor()->shape(), Qt::DragMoveCursor);
    QTest::mouseRelease(list->viewport(), Qt::LeftButton, {}, onto);
    QTRY_VERIFY(QFileInfo::exists(series + u'/' + volume + QStringLiteral("/其他/001.png")));
    QVERIFY(!QFileInfo::exists(other));
    QVERIFY(PanelOf(window)->isVisible());
}

void TestMainWindow::folderTreeDrag_theLocationOrAFolderHoldingIt_onlyBookmarked()
{
    // M28.5-19 (M28.5-18): the location and the folders holding it are not
    // moved: over a folder the forbidden cursor, let go there why; onto the
    // bookmarks bar, bookmarked as its menu does.
    const QString series = Data(QStringLiteral("系列"));
    CreateImages(series + QStringLiteral("/第1卷"), {QStringLiteral("001.png")});
    const QString other = Data(QStringLiteral("其他"));
    CreateImages(other, {QStringLiteral("001.png")});
    settings_->SetLeftPanelPinned(true);
    settings_->SetShowBookmarksBar(true);  // hidden at first (M18-08)
    MainWindow window(*settings_, paths_);
    window.resize(900, 600);
    window.SetFolderTreeRoots({{VfsPath{data_->path(), QString()}, QStringLiteral("資料")}});
    FolderTreeModel& model = window.GetFolderTreeModel();
    auto* tree = window.findChild<FolderTreeView*>();
    NavigateAndWait(window, series + QStringLiteral("/第1卷"));
    ShowWithFocusInList(window);
    QTest::mouseClick(FolderTreeButton(window), Qt::LeftButton);
    QTRY_COMPARE(TreeCurrent(window), series + QStringLiteral("/第1卷"));
    QTRY_VERIFY(model.IndexOf(VfsPath{other, QString()}).isValid());
    QTRY_VERIFY(IsTreeDrawn(window));
    const QPoint onto = tree->visualRect(model.IndexOf(VfsPath{other, QString()})).center();
    DragTreeItem(tree, model.IndexOf(VfsPath{series, QString()}), tree->viewport(), onto);
    QCOMPARE(QGuiApplication::overrideCursor()->shape(), Qt::ForbiddenCursor);
    QTest::mouseRelease(tree->viewport(), Qt::LeftButton, {}, onto);
    QVERIFY(Toasts(window).contains(
        QStringLiteral("Cannot move: this is the current location or one of its parent folders")));
    QVERIFY(QFileInfo::exists(series + QStringLiteral("/第1卷/001.png")));
    QVERIFY(!QFileInfo::exists(other + QStringLiteral("/系列")));

    auto* bar = window.findChild<BookmarkBar*>();
    QVERIFY(bar->isVisible());
    const QPoint on_bar(bar->width() / 2, bar->height() / 2);
    DragTreeItem(tree, model.IndexOf(VfsPath{series + QStringLiteral("/第1卷"), QString()}), bar,
                 on_bar);
    QTest::mouseRelease(bar, Qt::LeftButton, {}, on_bar);
    const BookmarkStore& bookmarks = window.GetBookmarks();
    QCOMPARE(bookmarks.GetBar().children.size(), qsizetype(1));
    QCOMPARE(bookmarks.GetBar().children.at(0).name, QStringLiteral("第1卷"));
    QCOMPARE(bookmarks.GetBar().children.at(0).location,
             (VfsPath{series + QStringLiteral("/第1卷"), QString()}));
    QVERIFY(QFileInfo::exists(series + QStringLiteral("/第1卷/001.png")));
}

void TestMainWindow::folderTreeDrag_previewMode_movedThere()
{
    // M28.5-19: in the modes of pages too, onto a folder of the tree; the
    // page as it was.
    const QString series = Data(QStringLiteral("系列"));
    CreateImages(series + QStringLiteral("/第1卷"),
                 {QStringLiteral("001.png"), QStringLiteral("002.png")});
    CreateImages(series + QStringLiteral("/第2卷"), {QStringLiteral("001.png")});
    CreateImages(series + QStringLiteral("/特典"), {QStringLiteral("001.png")});
    settings_->SetBarMode(LayoutBar::Left, BarMode::Shown);
    settings_->SetLeftPanelPinned(true);
    MainWindow window(*settings_, paths_);
    window.resize(900, 600);
    window.SetFolderTreeRoots({{VfsPath{data_->path(), QString()}, QStringLiteral("資料")}});
    FolderTreeModel& model = window.GetFolderTreeModel();
    auto* tree = window.findChild<FolderTreeView*>();
    EnterPreviewIn(window, series + QStringLiteral("/第1卷"), 1);
    QTest::mouseClick(FolderTreeButton(window), Qt::LeftButton);
    const VfsPath extra{series + QStringLiteral("/特典"), QString()};
    const VfsPath volume{series + QStringLiteral("/第2卷"), QString()};
    QTRY_VERIFY(model.IndexOf(extra).isValid() && model.IndexOf(volume).isValid());
    QTRY_VERIFY(IsTreeDrawn(window));
    const QPoint onto = tree->visualRect(model.IndexOf(volume)).center();
    DragTreeItem(tree, model.IndexOf(extra), tree->viewport(), onto);
    QCOMPARE(QGuiApplication::overrideCursor()->shape(), Qt::DragMoveCursor);
    QTest::mouseRelease(tree->viewport(), Qt::LeftButton, {}, onto);
    QTRY_VERIFY(QFileInfo::exists(series + QStringLiteral("/第2卷/特典/001.png")));
    QVERIFY(window.IsPreviewMode());
    QCOMPARE(Preview(window)->GetPageIndex(), 1);
}

void TestMainWindow::folderTreeDrag_readingModeIntoTheFolderShown_treeFollowsPagesKept()
{
    // M28.5-19 (code review): in the reading mode, a folder of the tree
    // moved into the folder shown is listed there, in the tree too (its
    // pages are not read again for it: test_ReadingPanel); a folder made
    // there in the tree has its name edited at once.
    const QString series = Data(QStringLiteral("系列"));
    CreateImages(series + QStringLiteral("/第1卷"),
                 {QStringLiteral("001.png"), QStringLiteral("002.png")});
    CreateImages(series + QStringLiteral("/特典"), {QStringLiteral("001.png")});
    settings_->SetBarMode(LayoutBar::Left, BarMode::Shown);
    settings_->SetLeftPanelPinned(true);
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    window.SetFolderTreeRoots({{VfsPath{data_->path(), QString()}, QStringLiteral("資料")}});
    FolderTreeModel& model = window.GetFolderTreeModel();
    auto* tree = window.findChild<FolderTreeView*>();
    EnterReadingIn(window, series + QStringLiteral("/第1卷"), 1);
    QTest::mouseClick(FolderTreeButton(window), Qt::LeftButton);
    const VfsPath extra{series + QStringLiteral("/特典"), QString()};
    const VfsPath shown{series + QStringLiteral("/第1卷"), QString()};
    QTRY_VERIFY(model.IndexOf(extra).isValid() && model.IndexOf(shown).isValid());
    QTRY_VERIFY(IsTreeDrawn(window));
    const QPoint onto = tree->visualRect(model.IndexOf(shown)).center();
    DragTreeItem(tree, model.IndexOf(extra), tree->viewport(), onto);
    QCOMPARE(QGuiApplication::overrideCursor()->shape(), Qt::DragMoveCursor);
    QTest::mouseRelease(tree->viewport(), Qt::LeftButton, {}, onto);
    QTRY_VERIFY(QFileInfo::exists(series + QStringLiteral("/第1卷/特典/001.png")));
    QTRY_VERIFY(
        model.IndexOf(VfsPath{series + QStringLiteral("/第1卷/特典"), QString()}).isValid());
    QVERIFY(window.IsReadingMode());

    const std::unique_ptr<QMenu> menu(window.CreateFolderTreeMenu(model.IndexOf(shown)));
    menu->findChild<QAction*>(QStringLiteral("actionTreeNewFolder"))->trigger();
    QTRY_VERIFY(tree->findChild<QLineEdit*>() != nullptr);
    QTRY_COMPARE(TreeCurrent(window), series + QStringLiteral("/第1卷/New folder"));
    QTest::keyClick(tree->findChild<QLineEdit*>(), Qt::Key_Escape);

    Action(window, "action_global_toggle_thumbnail_mode")->trigger();
    QTRY_VERIFY(!ThumbnailCenter(List(window), QStringLiteral("特典")).isNull());
}

void TestMainWindow::itemDrag_fileOperationRunning_theFoldersTakeNone()
{
    // One file operation at a time: while one runs, the thumbnails' folders
    // take no items.
    MainWindow window(*settings_, paths_);
    window.show();
    NavigateAndWait(window, Data(QStringLiteral("作品A")));
    auto* panel = window.findChild<ThumbnailPanel*>();
    auto* list = panel->findChild<QListView*>(QStringLiteral("thumbnailList"));
    const QPoint onto =
        list->viewport()->mapToGlobal(ThumbnailCenter(list, QStringLiteral("第1話")));
    const std::unique_ptr<QMimeData> data(
        ThumbnailModel::MimeOf({VfsPath{Data(QStringLiteral("作品A/001.jpg")), QString()}}));
    QCOMPARE(panel->DragOver(*data, onto), DropAnswer::Take);
    emit window.GetFileActions().BusyChanged(true);
    QCOMPARE(panel->DragOver(*data, onto), DropAnswer::Refuse);
    emit window.GetFileActions().BusyChanged(false);
    QCOMPARE(panel->DragOver(*data, onto), DropAnswer::Take);
    panel->DragLeft();
}

void TestMainWindow::itemDrag_overItselfOrElsewhere_forbiddenOnlyWhereItCannotGo()
{
    // M18.3-02: the forbidden cursor only over what cannot take the items
    // (an image); over themselves, the empty space, or what takes no such
    // drops (the toolbar, the window), the arrow; a folder, the move cursor.
    MainWindow window(*settings_, paths_);
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    NavigateAndWait(window, Data(QStringLiteral("作品A")));
    auto* list =
        window.findChild<ThumbnailPanel*>()->findChild<QListView*>(QStringLiteral("thumbnailList"));
    QWidget* viewport = list->viewport();
    const QPoint from = ThumbnailCenter(list, QStringLiteral("002.jpg"));
    const QPoint image = ThumbnailCenter(list, QStringLiteral("001.jpg"));
    const QPoint folder = ThumbnailCenter(list, QStringLiteral("第1話"));
    const QPoint empty(viewport->width() - 5, viewport->height() - 5);
    QVERIFY(!from.isNull() && !image.isNull() && !folder.isNull());
    QVERIFY(!list->indexAt(empty).isValid());
    const auto cursor_over = [](QWidget* widget, const QPoint& pos) {
        QCursor::setPos(widget->mapToGlobal(pos));  // offscreen: the widget under the mouse
        QTest::mouseMove(widget, pos);
        const QCursor* cursor = QGuiApplication::overrideCursor();
        return cursor != nullptr ? cursor->shape() : Qt::BitmapCursor;
    };
    QTest::mousePress(viewport, Qt::LeftButton, {}, from);
    QTest::mouseMove(viewport, from + QPoint(QApplication::startDragDistance() + 2, 0));
    QVERIFY(QGuiApplication::overrideCursor() != nullptr);
    QCOMPARE(cursor_over(viewport, from), Qt::ArrowCursor);
    QCOMPARE(cursor_over(viewport, empty), Qt::ArrowCursor);
    QCOMPARE(cursor_over(viewport, image), Qt::ForbiddenCursor);
    QCOMPARE(cursor_over(viewport, folder), Qt::DragMoveCursor);
    auto* toolbar = window.findChild<QToolBar*>();
    QVERIFY(toolbar != nullptr && toolbar->isVisible());
    QCOMPARE(cursor_over(toolbar, QPoint(toolbar->width() - 5, toolbar->height() / 2)),
             Qt::ArrowCursor);
    QTest::keyClick(viewport, Qt::Key_Escape);  // cancelled
    QVERIFY(QGuiApplication::overrideCursor() == nullptr);
    QTest::mouseRelease(viewport, Qt::LeftButton, {}, from);
    QVERIFY(QFileInfo::exists(Data(QStringLiteral("作品A/002.jpg"))));
}

void TestMainWindow::itemDrag_image_inTheWindowOverTheThumbnailsNotOverTheBookmarksBar()
{
    // M19-03: the drag's image is drawn in the window (no window of its own,
    // which Wayland would not let follow the mouse), over the thumbnails
    // under the mouse; over the bookmarks bar hidden, the bar showing where
    // the items go.
    settings_->SetShowBookmarksBar(true);  // hidden at first (M18-08)
    MainWindow window(*settings_, paths_);
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    NavigateAndWait(window, Data(QStringLiteral("作品A")));
    auto* list =
        window.findChild<ThumbnailPanel*>()->findChild<QListView*>(QStringLiteral("thumbnailList"));
    QWidget* viewport = list->viewport();
    const QPoint from = ThumbnailCenter(list, QStringLiteral("002.jpg"));
    const QPoint onto = ThumbnailCenter(list, QStringLiteral("第1話"));
    QVERIFY(!from.isNull() && !onto.isNull());
    QTest::mousePress(viewport, Qt::LeftButton, {}, from);
    QTest::mouseMove(viewport, from + QPoint(QApplication::startDragDistance() + 2, 0));
    auto* image = window.findChild<QLabel*>(QStringLiteral("bookmarkDragImage"));
    QVERIFY(image != nullptr && image->isVisible());
    QVERIFY(!image->isWindow());
    QCOMPARE(image->parentWidget(), &window);
    QCursor::setPos(viewport->mapToGlobal(onto));  // offscreen: the widget under the mouse
    QTest::mouseMove(viewport, onto);
    QVERIFY(image->geometry().contains(viewport->mapTo(&window, onto)));
    // Over the other widgets of the window: the last of them.
    const QWidget* top = nullptr;
    for (QObject* child : window.children()) {
        auto* widget = qobject_cast<QWidget*>(child);
        if (widget != nullptr && !widget->isWindow() && widget->isVisible()) {
            top = widget;
        }
    }
    QCOMPARE(top, image);
    // Over the folder, it still goes there: the image is not in the way.
    QVERIFY(QGuiApplication::overrideCursor() != nullptr);
    QCOMPARE(QGuiApplication::overrideCursor()->shape(), Qt::DragMoveCursor);
    auto* bar = window.findChild<BookmarkBar*>();
    QVERIFY(bar->isVisible());
    const QPoint on_bar(bar->width() / 2, bar->height() / 2);
    QCursor::setPos(bar->mapToGlobal(on_bar));
    QTest::mouseMove(bar, on_bar);
    QVERIFY(!image->isVisible());
    QTest::keyClick(viewport, Qt::Key_Escape);  // cancelled
    QVERIFY(!image->isVisible());
    QTest::mouseRelease(viewport, Qt::LeftButton, {}, from);
    QVERIFY(QFileInfo::exists(Data(QStringLiteral("作品A/002.jpg"))));
}

void TestMainWindow::bookmarkStar_clickedWithTheBubbleOpen_closesItOnly()
{
    // As Chrome's: the click is not given to the star after (Qt does so on
    // Windows), which would open it again; nor to the bookmarks bar.
    MainWindow window(*settings_, paths_);
    window.show();
    NavigateAndWait(window, Data(QStringLiteral("作品A")));
    BookmarkStar(window)->trigger();
    QPointer<BookmarkBubble> bubble = window.findChild<BookmarkBubble*>();
    QVERIFY(!bubble.isNull());
    QTRY_VERIFY(bubble->isVisible());
    const QToolButton* star = nullptr;
    for (const QToolButton* button : window.findChild<QLineEdit*>(QStringLiteral("locationEdit"))
                                         ->findChildren<QToolButton*>()) {
        if (button->defaultAction() == BookmarkStar(window)) {
            star = button;
        }
    }
    QVERIFY(star != nullptr);
    const QPoint on_star = star->mapToGlobal(star->rect().center());
    QTest::mousePress(bubble, Qt::LeftButton, {}, bubble->mapFromGlobal(on_star));
    QVERIFY(!bubble.isNull());
    QVERIFY(bubble->isHidden());
    QVERIFY(bubble->testAttribute(Qt::WA_NoMouseReplay));
    QTRY_VERIFY(bubble.isNull());
}

void TestMainWindow::emptyFolder_pathTypedOrMiddleClicked_backspaceGoesUp()
{
    // M18-01: the path of an empty folder typed in the location field: the
    // keys go to the view, as for any folder, so that Backspace goes up and
    // does not edit the path; also a click on the middle, the keys in the
    // location field (after the star's bubble, there).
    QVERIFY(QDir(Data(QStringLiteral("作品A"))).mkdir(QStringLiteral("空")));
    MainWindow window(*settings_, paths_);
    NavigateAndWait(window, Data(QStringLiteral("作品A")));
    ShowWithFocusInList(window);
    auto* location = window.findChild<QLineEdit*>(QStringLiteral("locationEdit"));
    const auto* view = window.findChild<ThumbnailPanel*>();
    const auto go_up = [&] {
        QTest::keyClick(QApplication::focusWidget(), Qt::Key_Backspace);
        QTRY_COMPARE(window.GetNavigator().GetLocation(),
                     (VfsPath{Data(QStringLiteral("作品A")), QString()}));
    };
    location->setFocus();
    location->setText(QDir::toNativeSeparators(Data(QStringLiteral("作品A/空"))));
    location->setModified(true);  // typed (keyClicks() types ASCII only)
    QSignalSpy ready(&window.GetNavigator(), &ContentNavigator::ItemsReady);
    QTest::keyClick(location, Qt::Key_Return);
    QVERIFY(ready.wait());
    QTRY_VERIFY(view->isAncestorOf(QApplication::focusWidget()));
    go_up();
    // Back in it, the keys in the location field: a click on the middle.
    NavigateAndWait(window, Data(QStringLiteral("作品A/空")));
    location->setFocus();
    QTRY_COMPARE(QApplication::focusWidget(), static_cast<QWidget*>(location));
    auto* message = view->findChild<QLabel*>(QStringLiteral("messageLabel"));
    QTest::mouseClick(message, Qt::LeftButton, {}, message->rect().center());
    QVERIFY(view->isAncestorOf(QApplication::focusWidget()));
    go_up();
}

void TestMainWindow::contextMenu_onAnImage_noBookmark()
{
    // Its book is bookmarked from the page with the star.
    MainWindow window(*settings_, paths_);
    NavigateAndWait(window, Data(QStringLiteral("作品A")));
    MakeCurrent(window, QStringLiteral("001.jpg"));
    const std::unique_ptr<QMenu> menu(window.CreateContextMenu(true));
    QVERIFY(menu->findChild<QAction*>(QStringLiteral("actionBookmarkItem")) == nullptr);
}

void TestMainWindow::bookmarkManager_menu_opensItNotModal()
{
    // docs/milestones/M18-bookmarks.md, 圖 4: from the Bookmarks menu; the
    // window can be used while it is open. Without a key at first.
    MainWindow window(*settings_, paths_);
    window.show();
    QAction* action = Action(window, "action_global_bookmark_manager");
    QVERIFY(action->shortcut().isEmpty());
    QVERIFY(OpenBookmarksMenu(window)->actions().contains(action));
    QVERIFY(window.findChild<BookmarkManagerDialog*>() == nullptr);  // made when wanted
    action->trigger();
    auto* manager = window.findChild<BookmarkManagerDialog*>();
    QVERIFY(manager != nullptr);
    QVERIFY(manager->isVisible());
    QVERIFY(!manager->isModal());
    // Closed and shown again: the same one.
    manager->close();
    action->trigger();
    QCOMPARE(window.findChildren<BookmarkManagerDialog*>().size(), qsizetype(1));
    QVERIFY(manager->isVisible());
}

void TestMainWindow::bookmarkManager_openABookmark_closesAndGoesThere()
{
    // In front of the window, it would hide what is opened.
    MainWindow window(*settings_, paths_);
    window.show();
    const BookmarkStore::Id id = window.GetBookmarks().AddBookmark(
        QStringLiteral("作品A"), VfsPath{Data(QStringLiteral("作品A")), QString()}, std::nullopt,
        BookmarkStore::kBar);
    Action(window, "action_global_bookmark_manager")->trigger();
    auto* manager = window.findChild<BookmarkManagerDialog*>();
    QVERIFY(manager != nullptr);
    // Active, its tree with the keys: Enter is the manager's then. Pressed
    // before, it went to the tree's own handling, which opens an item on
    // Windows and Linux but renames it on macOS (M19, CI).
    QVERIFY(QTest::qWaitForWindowActive(manager));
    manager->SetCurrent(id);
    QSignalSpy ready(&window.GetNavigator(), &ContentNavigator::ItemsReady);
    auto* tree = manager->findChild<QAbstractItemView*>(QStringLiteral("bookmarkTree"));
    QTest::keyClick(tree, Qt::Key_Return);
    QVERIFY(!manager->isVisible());
    QVERIFY(ready.wait());
    QCOMPARE(window.GetNavigator().GetLocation(),
             (VfsPath{Data(QStringLiteral("作品A")), QString()}));
}

void TestMainWindow::destroy_withTheBookmarkManager_itGoesBeforeTheBar()
{
    // Its icons are the bar's.
    QStringList order;
    {
        MainWindow window(*settings_, paths_);
        window.show();
        Action(window, "action_global_bookmark_manager")->trigger();
        connect(window.findChild<BookmarkManagerDialog*>(), &QObject::destroyed, this,
                [&order] { order << QStringLiteral("manager"); });
        connect(window.findChild<BookmarkBar*>(), &QObject::destroyed, this,
                [&order] { order << QStringLiteral("bar"); });
    }
    QCOMPARE(order, (QStringList{QStringLiteral("manager"), QStringLiteral("bar")}));
}

void TestMainWindow::openPaths_several_opensFirst()
{
    MainWindow window(*settings_, paths_);
    OpenAndWait(window, {Data(QStringLiteral("作品A/第1話")), Data(QStringLiteral("作品A"))});
    QCOMPARE(window.GetNavigator().GetLocation().host, Data(QStringLiteral("作品A/第1話")));
}

void TestMainWindow::openActions_default_haveShortcuts()
{
    MainWindow window(*settings_, paths_);
    QCOMPARE(Action(window, "action_global_open_file")->shortcut(),
             QKeySequence::fromString(QStringLiteral("Ctrl+O"), QKeySequence::PortableText));
    QCOMPARE(Action(window, "action_global_open_folder")->shortcut(),
             QKeySequence::fromString(QStringLiteral("Ctrl+Shift+O"), QKeySequence::PortableText));
}

void TestMainWindow::drop_localFiles_opensFirst()
{
    MainWindow window(*settings_, paths_);
    window.show();
    QMimeData data;
    data.setUrls({QUrl::fromLocalFile(Data(QStringLiteral("作品A/001.jpg"))),
                  QUrl::fromLocalFile(Data(QStringLiteral("作品A/第1話")))});
    QDragEnterEvent enter(QPointF(10, 10), Qt::CopyAction, &data, Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(&window, &enter);
    QVERIFY(enter.isAccepted());

    QSignalSpy ready(&window.GetNavigator(), &ContentNavigator::ItemsReady);
    QDropEvent drop(QPointF(10, 10), Qt::CopyAction, &data, Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(&window, &drop);
    QVERIFY(ready.wait());
    QCOMPARE(window.GetNavigator().GetLocation().host, Data(QStringLiteral("作品A")));
    QCOMPARE(window.findChild<ThumbnailPanel*>()->GetCurrentNode()->name,
             QStringLiteral("001.jpg"));
}

void TestMainWindow::drop_webAddress_isRefused()
{
    MainWindow window(*settings_, paths_);
    QMimeData data;
    data.setUrls({QUrl(QStringLiteral("https://example.com/001.jpg"))});
    QDragEnterEvent enter(QPointF(10, 10), Qt::CopyAction, &data, Qt::LeftButton, Qt::NoModifier);
    enter.setAccepted(false);
    QApplication::sendEvent(&window, &enter);
    QVERIFY(!enter.isAccepted());
}

void TestMainWindow::openLastLocation_existing_opensIt()
{
    settings_->SetLastLocation(VfsPath{Data(QStringLiteral("作品A/第1話")), QString()});
    MainWindow window(*settings_, paths_);
    QSignalSpy ready(&window.GetNavigator(), &ContentNavigator::ItemsReady);
    window.OpenLastLocation();
    QVERIFY(ready.wait());
    QCOMPARE(window.GetNavigator().GetLocation().host, Data(QStringLiteral("作品A/第1話")));
}

void TestMainWindow::openLastLocation_uncleanPath_isCleaned()
{
    // settings.json may have been edited by hand.
    settings_->SetLastLocation(
        VfsPath{QDir::toNativeSeparators(Data(QStringLiteral("作品A/./第1話/"))), QString()});
    MainWindow window(*settings_, paths_);
    QSignalSpy ready(&window.GetNavigator(), &ContentNavigator::ItemsReady);
    window.OpenLastLocation();
    QVERIFY(ready.wait());
    QCOMPARE(window.GetNavigator().GetLocation().host, Data(QStringLiteral("作品A/第1話")));
    QVERIFY(window.GetNavigator().CanGoUp());
}

void TestMainWindow::openLastLocation_gone_showsTheWelcomeScreen()
{
    // For example an external drive that is not connected: no error, the
    // welcome screen (docs/milestones/M30-startup-history.md, 設計重點 2.1).
    settings_->SetLastLocation(VfsPath{Data(QStringLiteral("已刪除")), QString()});
    MainWindow window(*settings_, paths_);
    window.show();
    QSignalSpy location_changed(&window.GetNavigator(), &ContentNavigator::LocationChanged);
    window.OpenLastLocation();
    QTRY_COMPARE(location_changed.count(), 2);  // the last location, then none
    QVERIFY(window.GetNavigator().GetLocation().host.isEmpty());
    QCOMPARE(window.windowTitle(), QStringLiteral("Tsuzuku"));
    QTRY_VERIFY(Thumbnails(window)->IsShowingWelcome());
    // The location stays saved for next time, when the drive may be back.
    window.close();
    QCOMPARE(settings_->GetLastLocation().host, Data(QStringLiteral("已刪除")));
}

void TestMainWindow::openLastLocation_none_showsTheWelcomeScreen()
{
    MainWindow window(*settings_, paths_);
    window.show();
    window.OpenLastLocation();
    QVERIFY(!IsShowingList(window));
    QVERIFY(Thumbnails(window)->IsShowingWelcome());
    QVERIFY(Thumbnails(window)->GetWelcomeView()->isVisible());
}

void TestMainWindow::welcome_noLocation_listsTheNewestBooksAsTheyChange()
{
    // docs/milestones/M30-startup-history.md, 設計重點 2.2: the newest ten,
    // as the History menu.
    MainWindow window(*settings_, paths_);
    ReadingHistory& history = window.GetReadingHistory();
    for (int i = 1; i <= 12; ++i) {
        history.Update(VfsPath{QStringLiteral("D:/漫畫/卷%1").arg(i), QString()},
                       QStringLiteral("1.jpg"), 0, 8);
    }
    window.show();
    window.OpenLastLocation();
    const WelcomeView* welcome = Thumbnails(window)->GetWelcomeView();
    QVERIFY(welcome->isVisible());
    QCOMPARE(welcome->GetListedLocations().size(), kRecentHistoryEntries);
    QCOMPARE(welcome->GetListedLocations().first(),
             (VfsPath{QStringLiteral("D:/漫畫/卷12"), QString()}));
    // Another read (or deleted in the whole history): as the history is.
    history.Remove({VfsPath{QStringLiteral("D:/漫畫/卷12"), QString()}});
    QCOMPARE(welcome->GetListedLocations().first(),
             (VfsPath{QStringLiteral("D:/漫畫/卷11"), QString()}));
}

void TestMainWindow::welcome_previewAndReading_offUntilThereIsALocation()
{
    // docs/milestones/M32.5-interface-structure.md, 規劃時找到的 1 (待確認問題
    // 9 的 A): no pages to show before a location: the preview and the
    // reading modes' actions off, their keys and buttons doing nothing (2
    // and 3 said "There are no images in this folder" before).
    MainWindow window(*settings_, paths_);
    window.show();
    window.activateWindow();
    QVERIFY(QTest::qWaitForWindowActive(&window));
    window.OpenLastLocation();  // none yet: the welcome screen
    QVERIFY(Thumbnails(window)->GetWelcomeView()->isVisible());
    QAction* preview = Action(window, "action_global_toggle_preview_mode");
    QAction* reading = Action(window, "action_global_toggle_reading_mode");
    QVERIFY(!preview->isEnabled());
    QVERIFY(!reading->isEnabled());
    QTest::keyClick(&window, Qt::Key_2);
    QTest::keyClick(&window, Qt::Key_3);
    QVERIFY(IsThumbnailMode(window));
    QVERIFY2(Toasts(window).isEmpty(), qPrintable(Toasts(window).join(u'\n')));
    CreateImages(Data(QStringLiteral("卷1")), {QStringLiteral("001.png")});
    NavigateAndWait(window, Data(QStringLiteral("卷1")));
    QVERIFY(preview->isEnabled());
    QVERIFY(reading->isEnabled());
}

void TestMainWindow::welcome_book_opensItsPageInItsMode()
{
    const QString album = Data(QStringLiteral("畫冊"));
    CreateImages(album,
                 {QStringLiteral("001.png"), QStringLiteral("002.png"), QStringLiteral("003.png")});
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    window.GetReadingHistory().Update(VfsPath{album, QString()}, QStringLiteral("002.png"), 1, 3);
    window.show();
    window.OpenLastLocation();
    auto* book = Thumbnails(window)->GetWelcomeView()->findChild<QAbstractButton*>(
        QStringLiteral("welcomeBook"));
    QVERIFY(book != nullptr);
    QSignalSpy finished(&window, &MainWindow::LoadingFinished);

    book->click();
    QVERIFY(finished.wait());

    // As the History menu's entries: its page, in the mode it was read in.
    QVERIFY(window.IsPreviewMode());
    QCOMPARE(window.GetNavigator().GetLocation(), (VfsPath{album, QString()}));
    QCOMPARE(Preview(window)->GetPagePath().GetName(), QStringLiteral("002.png"));
    QVERIFY(!Thumbnails(window)->IsShowingWelcome());
}

void TestMainWindow::welcome_allHistoryLink_opensTheWindowWithItsKey()
{
    MainWindow window(*settings_, paths_);
    window.GetReadingHistory().Update(VfsPath{QStringLiteral("D:/漫畫/卷1"), QString()},
                                      QStringLiteral("1.jpg"), 0, 8);
    window.show();
    window.OpenLastLocation();
    auto* link = Thumbnails(window)->GetWelcomeView()->findChild<QPushButton*>(
        QStringLiteral("welcomeAllHistory"));
    QCOMPARE(link->text(),
             QStringLiteral("Reading History Manager… (%1)")
                 .arg(QKeySequence(QStringLiteral("Ctrl+H")).toString(QKeySequence::NativeText)));
    // Set to another key: said so.
    Action(window, "action_global_all_reading_history")
        ->setShortcut(QKeySequence(QStringLiteral("Ctrl+Shift+H")));
    QCOMPARE(
        link->text(),
        QStringLiteral("Reading History Manager… (%1)")
            .arg(QKeySequence(QStringLiteral("Ctrl+Shift+H")).toString(QKeySequence::NativeText)));

    link->click();
    auto* dialog = window.findChild<ReadingHistoryDialog*>(QStringLiteral("readingHistoryDialog"));
    QVERIFY(dialog != nullptr);
    QVERIFY(dialog->isVisible());
}

void TestMainWindow::welcome_userGuide_opensThisVersionsGuideInItsLanguage()
{
    // 待確認問題 5: on GitHub, of this version (its tag), in Chinese with
    // the Chinese interface.
    QList<QUrl> opened;
    SystemOpen::SetOpenerForTesting([&opened](const QUrl& url) {
        opened << url;
        return true;
    });
    const auto restore = qScopeGuard([] { SystemOpen::SetOpenerForTesting({}); });
    {
        MainWindow window(*settings_, paths_);
        window.show();
        window.OpenLastLocation();
        Thumbnails(window)
            ->GetWelcomeView()
            ->findChild<QPushButton*>(QStringLiteral("welcomeUserGuide"))
            ->click();
    }
    settings_->SetLanguage(QStringLiteral("en"));
    {
        MainWindow window(*settings_, paths_);
        window.show();
        window.OpenLastLocation();
        Thumbnails(window)
            ->GetWelcomeView()
            ->findChild<QPushButton*>(QStringLiteral("welcomeUserGuide"))
            ->click();
    }
    const QString base = QStringLiteral("https://github.com/terry0174/tsuzuku/blob/v%1/docs/")
                             .arg(QStringLiteral(TSUZUKU_VERSION));
    QCOMPARE(opened, (QList<QUrl>{QUrl(base + QStringLiteral("USER_GUIDE.zh-TW.md")),
                                  QUrl(base + QStringLiteral("USER_GUIDE.md"))}));
}

void TestMainWindow::userGuide_systemsLanguage_itsGuide()
{
    // M33: the language the system's setting stands for.
    QList<QUrl> opened;
    SystemOpen::SetOpenerForTesting([&opened](const QUrl& url) {
        opened << url;
        return true;
    });
    const auto restore = qScopeGuard([] { SystemOpen::SetOpenerForTesting({}); });
    settings_->SetLanguage(QStringLiteral("system"));
    SetSystemLanguagesForTesting(QStringList{QStringLiteral("en-US")});
    {
        MainWindow window(*settings_, paths_);
        Action(window, "action_global_user_guide")->trigger();
    }
    SetSystemLanguagesForTesting(QStringList{QStringLiteral("zh-Hant-TW")});
    {
        MainWindow window(*settings_, paths_);
        Action(window, "action_global_user_guide")->trigger();
    }
    // Simplified Chinese: the Chinese guide, which is not translated (待確認問題 2).
    SetSystemLanguagesForTesting(QStringList{QStringLiteral("zh-CN")});
    {
        MainWindow window(*settings_, paths_);
        Action(window, "action_global_user_guide")->trigger();
    }
    const QString base = QStringLiteral("https://github.com/terry0174/tsuzuku/blob/v%1/docs/")
                             .arg(QStringLiteral(TSUZUKU_VERSION));
    QCOMPARE(opened, (QList<QUrl>{QUrl(base + QStringLiteral("USER_GUIDE.md")),
                                  QUrl(base + QStringLiteral("USER_GUIDE.zh-TW.md")),
                                  QUrl(base + QStringLiteral("USER_GUIDE.zh-TW.md"))}));
}

void TestMainWindow::helpMenu_userGuide_firstWithF1OpensTheGuide()
{
    // docs/milestones/M30-startup-history.md, M30-09: at the top of the Help
    // menu, F1 as in Windows programs; the page of the welcome screen's link.
    QList<QUrl> opened;
    SystemOpen::SetOpenerForTesting([&opened](const QUrl& url) {
        opened << url;
        return true;
    });
    const auto restore = qScopeGuard([] { SystemOpen::SetOpenerForTesting({}); });
    MainWindow window(*settings_, paths_);
    window.show();
    QAction* guide = Action(window, "action_global_user_guide");
    QVERIFY(guide != nullptr);
    QCOMPARE(window.findChild<QMenu*>(QStringLiteral("menuHelp"))->actions().first(), guide);
    QCOMPARE(guide->text(), QStringLiteral("&User Guide…"));
    QCOMPARE(guide->shortcut(), QKeySequence(Qt::Key_F1));
    guide->trigger();
    const QString base = QStringLiteral("https://github.com/terry0174/tsuzuku/blob/v%1/docs/")
                             .arg(QStringLiteral(TSUZUKU_VERSION));
    QCOMPARE(opened, QList<QUrl>{QUrl(base + QStringLiteral("USER_GUIDE.zh-TW.md"))});
}

void TestMainWindow::startup_welcome_showsItWithoutOpening()
{
    // docs/milestones/M30-startup-history.md, 設計重點 1.1.
    settings_->SetStartupOpen(StartupOpen::Welcome);
    settings_->SetLastLocation(VfsPath{Data(QStringLiteral("作品A")), QString()});
    MainWindow window(*settings_, paths_);
    window.show();
    window.OpenLastLocation();
    QVERIFY(Thumbnails(window)->IsShowingWelcome());
    QVERIFY(window.GetNavigator().GetLocation().host.isEmpty());
    QVERIFY(Toasts(window).isEmpty());
    // Kept for when another choice is made.
    window.close();
    QCOMPARE(settings_->GetLastLocation().host, Data(QStringLiteral("作品A")));
}

void TestMainWindow::startup_lastFolder_opensItInTheThumbnailsWhateverTheMode()
{
    // The default, as before M30: in the thumbnails, also when it was read.
    const QString album = Data(QStringLiteral("畫冊"));
    CreateImages(album,
                 {QStringLiteral("001.png"), QStringLiteral("002.png"), QStringLiteral("003.png")});
    QCOMPARE(settings_->GetStartupOpen(), StartupOpen::LastFolder);
    settings_->SetLastLocation(VfsPath{album, QString()});
    settings_->SetLastView(LastView{ViewMode::Preview, QStringLiteral("002.png"), 1, QString()});
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    window.show();
    QSignalSpy ready(&window.GetNavigator(), &ContentNavigator::ItemsReady);
    window.OpenLastLocation();
    QVERIFY(ready.wait());
    QCOMPARE(window.GetNavigator().GetLocation(), (VfsPath{album, QString()}));
    QVERIFY(IsThumbnailMode(window));
    QVERIFY(IsShowingList(window));
}

void TestMainWindow::startup_lastLocation_opensThePageInItsMode_data()
{
    QTest::addColumn<int>("mode");
    QTest::addColumn<QString>("page_name");
    QTest::addColumn<int>("page_index");
    QTest::newRow("preview") << int(ViewMode::Preview) << QStringLiteral("002.png") << 1;
    QTest::newRow("reading") << int(ViewMode::Reading) << QStringLiteral("002.png") << 1;
    // Renamed since: the page at its place.
    QTest::newRow("renamed") << int(ViewMode::Preview) << QStringLiteral("002b.png") << 1;
}

void TestMainWindow::startup_lastLocation_opensThePageInItsMode()
{
    // 設計重點 1.2: its mode, at its page.
    QFETCH(int, mode);
    QFETCH(QString, page_name);
    QFETCH(int, page_index);
    const QString album = Data(QStringLiteral("畫冊"));
    CreateImages(album,
                 {QStringLiteral("001.png"), QStringLiteral("002.png"), QStringLiteral("003.png")});
    settings_->SetStartupOpen(StartupOpen::LastLocation);
    settings_->SetLastLocation(VfsPath{album, QString()});
    settings_->SetLastView(LastView{static_cast<ViewMode>(mode), page_name, page_index, QString()});
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    window.show();

    window.OpenLastLocation();

    if (static_cast<ViewMode>(mode) == ViewMode::Reading) {
        QTRY_VERIFY(window.IsReadingMode());
        QTRY_COMPARE(Reading(window)->GetCurrentPage(), 1);
    } else {
        QTRY_VERIFY(window.IsPreviewMode());
        QTRY_COMPARE(Preview(window)->GetPagePath().GetName(), QStringLiteral("002.png"));
    }
    QCOMPARE(window.GetNavigator().GetLocation(), (VfsPath{album, QString()}));
}

void TestMainWindow::startup_lastLocationThumbnails_choosesTheItemAgain()
{
    settings_->SetStartupOpen(StartupOpen::LastLocation);
    settings_->SetLastLocation(VfsPath{Data(QStringLiteral("作品A")), QString()});
    settings_->SetLastView(LastView{ViewMode::Thumbnail, QString(), 0, QStringLiteral("002.jpg")});
    MainWindow window(*settings_, paths_);
    window.show();
    QSignalSpy ready(&window.GetNavigator(), &ContentNavigator::ItemsReady);
    window.OpenLastLocation();
    QVERIFY(ready.wait());
    QVERIFY(IsThumbnailMode(window));
    const VfsNode* current = Thumbnails(window)->GetCurrentNode();
    QVERIFY(current != nullptr);
    QCOMPARE(current->name, QStringLiteral("002.jpg"));
    QCOMPARE(Thumbnails(window)->GetSelectedNodes().size(), 1);
}

void TestMainWindow::startup_lastLocationGone_welcomeAndToast_data()
{
    QTest::addColumn<int>("open");
    QTest::newRow("last folder") << int(StartupOpen::LastFolder);
    QTest::newRow("last location") << int(StartupOpen::LastLocation);
}

void TestMainWindow::startup_lastLocationGone_welcomeAndToast()
{
    // 設計重點 1.3: said, where only the log had it before.
    QFETCH(int, open);
    settings_->SetStartupOpen(static_cast<StartupOpen>(open));
    settings_->SetLastLocation(VfsPath{Data(QStringLiteral("已刪除")), QString()});
    settings_->SetLastView(LastView{ViewMode::Preview, QStringLiteral("002.png"), 1, QString()});
    MainWindow window(*settings_, paths_);
    window.show();
    window.OpenLastLocation();
    QTRY_VERIFY(Thumbnails(window)->IsShowingWelcome());
    QTRY_COMPARE(Toasts(window), QStringList{QStringLiteral("The last location cannot be opened")});
    QVERIFY(window.GetNavigator().GetLocation().host.isEmpty());
    QVERIFY(IsThumbnailMode(window));
}

void TestMainWindow::startup_pathsGiven_openThemWhateverTheChoice()
{
    // 設計重點 1.4: opening with Tsuzuku (the command line) comes first.
    settings_->SetStartupOpen(StartupOpen::Welcome);
    settings_->SetLastLocation(VfsPath{Data(QStringLiteral("作品A/第1話")), QString()});
    MainWindow window(*settings_, paths_);
    window.show();
    QSignalSpy ready(&window.GetNavigator(), &ContentNavigator::ItemsReady);
    window.OpenPaths({Data(QStringLiteral("作品A"))});
    QVERIFY(ready.wait());
    QCOMPARE(window.GetNavigator().GetLocation().host, Data(QStringLiteral("作品A")));
    QVERIFY(!Thumbnails(window)->IsShowingWelcome());
}

void TestMainWindow::close_eachMode_keepsHowItWasShown()
{
    // 設計重點 1.2: kept beside the last location, whatever is chosen.
    const QString album = Data(QStringLiteral("畫冊"));
    CreateImages(album,
                 {QStringLiteral("001.png"), QStringLiteral("002.png"), QStringLiteral("003.png")});
    {
        MainWindow window(*settings_, paths_);
        window.resize(800, 600);
        EnterPreviewIn(window, album, 1);
        window.close();
    }
    QCOMPARE(settings_->GetLastLocation(), (VfsPath{album, QString()}));
    QCOMPARE(settings_->GetLastView(),
             (LastView{ViewMode::Preview, QStringLiteral("002.png"), 1, QString()}));
    {
        MainWindow window(*settings_, paths_);
        window.resize(800, 600);
        EnterReadingIn(window, album, 1);
        QTRY_COMPARE(Reading(window)->GetCurrentPage(), 1);  // the page at the middle
        window.close();
    }
    QCOMPARE(settings_->GetLastView(),
             (LastView{ViewMode::Reading, QStringLiteral("002.png"), 1, QString()}));
    {
        MainWindow window(*settings_, paths_);
        window.resize(800, 600);
        NavigateAndWait(window, album);
        ShowWithFocusInList(window);
        MakeCurrent(window, QStringLiteral("003.png"));
        window.close();
    }
    QCOMPARE(settings_->GetLastView(),
             (LastView{ViewMode::Thumbnail, QString(), 0, QStringLiteral("003.png")}));
}

void TestMainWindow::welcome_enterOnABookOrALink_opensIt()
{
    // In the thumbnails' place, the welcome screen's keys are its own: not
    // the thumbnail mode's Enter (Open, of no item) or arrows (code review).
    const QString album = Data(QStringLiteral("畫冊"));
    CreateImages(album, {QStringLiteral("001.png"), QStringLiteral("002.png")});
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    window.GetReadingHistory().Update(VfsPath{album, QString()}, QStringLiteral("002.png"), 1, 2);
    window.show();
    window.activateWindow();
    QVERIFY(QTest::qWaitForWindowActive(&window));
    window.OpenLastLocation();
    WelcomeView* welcome = Thumbnails(window)->GetWelcomeView();
    auto* link = welcome->findChild<QPushButton*>(QStringLiteral("welcomeAllHistory"));
    link->setFocus();
    QTest::keyClick(link, Qt::Key_Return);
    auto* dialog = window.findChild<ReadingHistoryDialog*>(QStringLiteral("readingHistoryDialog"));
    QVERIFY(dialog != nullptr && dialog->isVisible());
    dialog->close();
    window.activateWindow();
    QVERIFY(QTest::qWaitForWindowActive(&window));

    auto* book = welcome->findChild<QAbstractButton*>(QStringLiteral("welcomeBook"));
    book->setFocus();
    QSignalSpy finished(&window, &MainWindow::LoadingFinished);
    QTest::keyClick(book, Qt::Key_Return);
    QVERIFY(finished.wait());
    QVERIFY(window.IsPreviewMode());
    QCOMPARE(Preview(window)->GetPagePath().GetName(), QStringLiteral("002.png"));
}

void TestMainWindow::welcome_shortcutsLink_opensTheSettingsOnTheKeys()
{
    MainWindow window(*settings_, paths_);
    window.show();
    window.OpenLastLocation();
    QString shown;
    QTimer::singleShot(0, &window, [&shown] {
        QPointer<QWidget> dialog = QApplication::activeModalWidget();
        if (dialog) {
            const auto* categories =
                dialog->findChild<CategoryList*>(QStringLiteral("settingsCategories"));
            shown = categories != nullptr ? categories->CategoryName(categories->CurrentCategory())
                                          : QStringLiteral("(no categories)");
            dialog->close();
        }
    });
    Thumbnails(window)
        ->GetWelcomeView()
        ->findChild<QPushButton*>(QStringLiteral("welcomeShortcuts"))
        ->click();  // returns when closed
    QCOMPARE(shown, QStringLiteral("&Keyboard Shortcuts"));
}

void TestMainWindow::close_withLocation_savesLastLocation()
{
    {
        MainWindow window(*settings_, paths_);
        window.show();
        OpenAndWait(window, {Data(QStringLiteral("作品A"))});
        window.close();
    }
    Settings reloaded(paths_.GetSettingsFile());
    reloaded.Load();
    QCOMPARE(reloaded.GetLastLocation(), (VfsPath{Data(QStringLiteral("作品A")), QString()}));
}

void TestMainWindow::thumbnails_failedImages_areReportedAndClearedOnNavigation()
{
    // The test images are not real images: their thumbnails fail; nor is
    // the archive one, which cannot be opened (M9).
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    window.show();
    ErrorCenter& errors = window.GetErrorCenter();
    NavigateAndWait(window, Data(QStringLiteral("作品A")));
    QTRY_COMPARE(errors.GetErrors().size(), 3);  // 001.jpg, 002.jpg and 第2卷.zip
    NavigateAndWait(window, Data(QStringLiteral("作品A/第1話")));
    QTRY_COMPARE(errors.GetErrors().size(), 1);
    QCOMPARE(errors.GetErrors().first().path.host, Data(QStringLiteral("作品A/第1話/001.jpg")));
}

void TestMainWindow::isLoading_untilTheFirstScreenIsShown()
{
    // --screenshot waits for this.
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    window.show();
    QSignalSpy finished(&window, &MainWindow::LoadingFinished);
    window.OpenPaths({Data(QStringLiteral("作品A"))});
    QVERIFY(window.IsLoading());
    QVERIFY(finished.wait());
    QVERIFY(!window.IsLoading());
}

void TestMainWindow::isLoading_openedImage_untilItsPageIsShown()
{
    // --screenshot of an image opened from the command line waits for the
    // page (here one that fails) and the listing of its folder.
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    window.show();
    QSignalSpy finished(&window, &MainWindow::LoadingFinished);
    window.OpenPaths({Data(QStringLiteral("作品A/002.jpg"))});
    QVERIFY(window.IsPreviewMode());
    QVERIFY(window.IsLoading());
    QVERIFY(finished.wait());
    QVERIFY(!window.IsLoading());
    QCOMPARE(finished.count(), 1);
    QVERIFY(!Preview(window)->GetPage().path.host.isEmpty());
    QVERIFY(window.GetNavigator().GetItems().size() > 0);
}

void TestMainWindow::isLoading_previewLeftWhileOpening_finishesWithTheThumbnails()
{
    // An image opened whose folder has no images once listed (gone, or
    // another folder gone to meanwhile): the thumbnails show it, and the
    // loading finishes with them.
    const QString album = Data(QStringLiteral("畫冊"));
    CreateImages(album, {QStringLiteral("001.png")});
    const QString empty = Data(QStringLiteral("空的"));
    QVERIFY(QDir().mkpath(empty));
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    window.show();
    QSignalSpy finished(&window, &MainWindow::LoadingFinished);
    window.OpenPaths({album + QStringLiteral("/001.png")});
    QVERIFY(window.IsPreviewMode());
    window.GetNavigator().Navigate(VfsPath{empty, QString()});
    QTRY_VERIFY(!window.IsPreviewMode());
    QTRY_COMPARE(finished.count(), 1);
    QVERIFY(!window.IsLoading());
}

void TestMainWindow::debugOverlay_keyGiven_showsItInThePreviewModeAndIsSaved()
{
    // docs/milestones/M8-cache-and-timing.md, 效能計時與除錯覆蓋層: its key,
    // kept for the next start, shown only in the preview mode. No key by
    // default since M32 (R2-U90: F12 pressed by mistake showed it): given
    // one, as on the shortcuts' tab.
    const QString album = Data(QStringLiteral("畫冊"));
    CreateImages(album, {QStringLiteral("001.png"), QStringLiteral("002.png")});
    MainWindow window(*settings_, paths_);
    EnterPreviewIn(window, album, 0);
    const auto* overlay = Preview(window)->findChild<DebugOverlay*>();
    QVERIFY(overlay != nullptr);
    QVERIFY(!overlay->isVisible());
    QAction* toggle = Action(window, "action_global_toggle_debug_overlay");
    QVERIFY(toggle != nullptr);
    QVERIFY(!toggle->isChecked());
    QTest::keyClick(Preview(window), Qt::Key_F12);
    QVERIFY(!toggle->isChecked());  // no key by default
    QVERIFY(window.GetShortcuts().SetShortcuts(KeyContext::Global, KeyAction::ToggleDebugOverlay,
                                               {QKeySequence(Qt::Key_F12)}));
    QTest::keyClick(Preview(window), Qt::Key_F12);
    QVERIFY(toggle->isChecked());
    QVERIFY(overlay->isVisible());
    QVERIFY(settings_->GetShowDebugOverlay());
    QTRY_VERIFY(SavedSettings()->GetShowDebugOverlay());
    // Not over the thumbnails.
    QTest::keyClick(Preview(window), Qt::Key_Escape);
    QVERIFY(!window.IsPreviewMode());
    QVERIFY(!overlay->isVisible());
    // Switched off there, it is not shown in the preview mode either.
    QTest::keyClick(List(window), Qt::Key_F12);
    QVERIFY(!toggle->isChecked());
    QVERIFY(!settings_->GetShowDebugOverlay());
    EnterPreviewIn(window, album, 1);
    QVERIFY(!overlay->isVisible());
    QTRY_VERIFY(!SavedSettings()->GetShowDebugOverlay());
}

void TestMainWindow::debugOverlay_onInSettings_isShownInThePreviewMode()
{
    settings_->SetShowDebugOverlay(true);
    const QString album = Data(QStringLiteral("畫冊"));
    CreateImages(album, {QStringLiteral("001.png")});
    MainWindow window(*settings_, paths_);
    QVERIFY(Action(window, "action_global_toggle_debug_overlay")->isChecked());
    EnterPreviewIn(window, album, 0);
    const auto* overlay = Preview(window)->findChild<DebugOverlay*>();
    QVERIFY(overlay->isVisible());
    QTRY_VERIFY(overlay->GetLines().value(0).startsWith(QStringLiteral("001.png")));
    // The thumbnails' cache too.
    QVERIFY2(overlay->GetLines().last().contains(QStringLiteral("Thumbnail cache ")),
             qPrintable(overlay->GetLines().last()));
    // Changed in the settings while running.
    settings_->SetShowDebugOverlay(false);
    window.ApplySettings();
    QVERIFY(!Action(window, "action_global_toggle_debug_overlay")->isChecked());
    QVERIFY(!overlay->isVisible());
}

void TestMainWindow::cacheSettings_areAppliedAtStartAndWhileRunning()
{
    // docs/milestones/M8-cache-and-timing.md: cache.memory_limit_mb,
    // cache.preload_pages, and the thumbnails' limit, 128 MB unless set.
    settings_->SetPageMemoryLimitMb(64);
    settings_->SetPreloadPages(2);
    MainWindow window(*settings_, paths_);
    const PreviewPanel* preview = Preview(window);
    QCOMPARE(preview->GetPreloadPages(), 2);
    QCOMPARE(preview->GetCache().GetMaxBytes(), qint64(64) << 20);
    QCOMPARE(window.GetThumbnailService().GetMaxCacheBytes(), qint64(128) << 20);
    settings_->SetPageMemoryLimitMb(512);
    settings_->SetPreloadPages(0);
    window.ApplySettings();
    QCOMPARE(preview->GetPreloadPages(), 0);
    QCOMPARE(preview->GetCache().GetMaxBytes(), qint64(512) << 20);
}

void TestMainWindow::pixelLimit_changed_letsThePagesKeptGo()
{
    // A page kept as too large may not be with another limit.
    const QString album = Data(QStringLiteral("畫冊"));
    CreateImages(album, {QStringLiteral("001.png"), QStringLiteral("002.png")});
    MainWindow window(*settings_, paths_);
    EnterPreviewIn(window, album, 0);
    QTRY_VERIFY(Preview(window)->GetCache().GetCount() > 0);
    settings_->SetMaxImageMegapixels(500);
    window.ApplySettings();
    QCOMPARE(Preview(window)->GetCache().GetCount(), 0);
}

void TestMainWindow::pixelLimit_raised_thumbnailsTooLargeMadeWithoutRefreshing()
{
    // A thumbnail too large for the limit is made once the limit is raised,
    // without F5 (docs/milestones/M24-core-fixes.md): its size shows then.
    const QString album = Data(QStringLiteral("大圖"));
    QVERIFY(QDir().mkpath(album));
    QImage large(4000, 2600, QImage::Format_RGB32);  // 10.4 million pixels
    large.fill(Qt::gray);
    QVERIFY(large.save(album + QStringLiteral("/001.png")));
    settings_->SetMaxImageMegapixels(10);
    MainWindow window(*settings_, paths_);
    QSignalSpy changed(&window.GetThumbnailService(), &ThumbnailService::ThumbnailChanged);
    NavigateAndWait(window, album);
    ShowWithFocusInList(window);      // the thumbnails in view are made
    QTRY_VERIFY(!changed.isEmpty());  // too large
    QListView* list = List(window);
    list->setCurrentIndex(list->model()->index(0, 0));
    const QLabel* selection = window.findChild<QLabel*>(QStringLiteral("selectionLabel"));
    QVERIFY(!selection->text().contains(QStringLiteral("4000 × 2600")));
    settings_->SetMaxImageMegapixels(20);
    window.ApplySettings();
    QTRY_VERIFY2(selection->text().contains(QStringLiteral("4000 × 2600")),
                 qPrintable(selection->text()));
}

void TestMainWindow::readingHistory_pageShown_isRecordedWithItsFolder()
{
    // docs/milestones/M10-progress-diagnostics.md, 閱讀歷史: the page shown in
    // the preview mode, with its folder, as the pages are turned.
    const QString album = Data(QStringLiteral("畫冊"));
    CreateImages(album,
                 {QStringLiteral("001.png"), QStringLiteral("002.png"), QStringLiteral("003.png")});
    MainWindow window(*settings_, paths_);
    window.SetFirstPageRecordDelay(kNotWithinTheTestMs);
    window.resize(800, 600);
    const ReadingHistory& history = window.GetReadingHistory();

    EnterPreviewIn(window, album, 1);
    // The page shown as the book opens: not where it was read to (yet:
    // docs/milestones/M30-startup-history.md, M30-08).
    QVERIFY(history.GetEntries().isEmpty());

    QSignalSpy shown(Preview(window), &PreviewPanel::PageShown);
    Preview(window)->NextPage();
    QVERIFY(shown.wait());
    QCOMPARE(history.GetEntries().size(), 1);
    const ReadingHistory::Entry& entry = history.GetEntries()[0];
    QCOMPARE(entry.location, (VfsPath{album, QString()}));
    QCOMPARE(entry.page_name, QStringLiteral("003.png"));
    QCOMPARE(entry.page_index, 2);
    QCOMPARE(entry.page_count, 3);

    Preview(window)->PreviousPage();
    QVERIFY(shown.wait());
    QCOMPARE(history.GetEntries().size(), 1);
    QCOMPARE(history.GetEntries()[0].page_name, QStringLiteral("002.png"));
    QCOMPARE(history.GetEntries()[0].page_index, 1);
}

void TestMainWindow::readingHistory_bookOpenedAgain_keepsItsPageUntilAnotherIsShown()
{
    // docs/milestones/M30-startup-history.md, M30-08: a book read to its third
    // page, opened again as a folder is opened (its first page in the
    // preview mode): where it was read to stays; another page shown, that
    // one is recorded at once.
    const QString album = Data(QStringLiteral("畫冊"));
    CreateImages(album, {QStringLiteral("001.png"), QStringLiteral("002.png"),
                         QStringLiteral("003.png"), QStringLiteral("004.png")});
    settings_->SetOpenFolderMode(ViewMode::Preview);
    MainWindow window(*settings_, paths_);
    window.SetFirstPageRecordDelay(kNotWithinTheTestMs);
    window.resize(800, 600);
    const ReadingHistory& history = window.GetReadingHistory();
    QSignalSpy finished(&window, &MainWindow::LoadingFinished);
    window.OpenPaths({album});
    QVERIFY(finished.wait());
    QSignalSpy shown(Preview(window), &PreviewPanel::PageShown);
    Preview(window)->NextPage();
    QVERIFY(shown.wait());
    Preview(window)->NextPage();
    QVERIFY(shown.wait());
    QCOMPARE(history.GetEntries().size(), 1);
    QCOMPARE(history.GetEntries()[0].page_index, 2);

    NavigateAndWait(window, data_->path());
    window.OpenPaths({album});
    QVERIFY(finished.wait());
    QVERIFY(window.IsPreviewMode());
    QCOMPARE(Preview(window)->GetPageIndex(), 0);
    QCOMPARE(history.GetEntries().size(), 1);
    QCOMPARE(history.GetEntries()[0].page_index, 2);

    Preview(window)->NextPage();
    QVERIFY(shown.wait());
    QCOMPARE(history.GetEntries()[0].page_index, 1);
}

void TestMainWindow::readingHistory_pageAsTheBookOpenedSeenAWhile_recorded()
{
    // M30-08: the page shown as the book opens, seen a while (a tenth of a
    // second, M30-17): read to there after all.
    const QString album = Data(QStringLiteral("畫冊"));
    CreateImages(album,
                 {QStringLiteral("001.png"), QStringLiteral("002.png"), QStringLiteral("003.png")});
    MainWindow window(*settings_, paths_);
    QCOMPARE(window.GetFirstPageRecordDelay(), 100);
    window.SetFirstPageRecordDelay(kNotWithinTheTestMs);
    window.resize(800, 600);
    const ReadingHistory& history = window.GetReadingHistory();
    EnterPreviewIn(window, album, 1);
    QVERIFY(history.GetEntries().isEmpty());
    window.SetFirstPageRecordDelay(50);  // seen long enough now
    QTRY_COMPARE(history.GetEntries().size(), 1);
    QCOMPARE(history.GetEntries()[0].page_index, 1);
    QCOMPARE(history.GetEntries()[0].page_name, QStringLiteral("002.png"));
}

void TestMainWindow::readingHistory_readingModeOpenedAtALaterPage_heldAsWell()
{
    // M30-08 in the reading mode, a book opened at its second page: held as
    // in the preview mode. The page at the top of the column, told as the
    // mode was laid out before the page was shown (RD-05, M31.5), was taken
    // for the page the book opened at, and the second page recorded at once.
    const QString album = Data(QStringLiteral("條漫"));
    CreateImages(album,
                 {QStringLiteral("001.png"), QStringLiteral("002.png"), QStringLiteral("003.png")});
    MainWindow window(*settings_, paths_);
    window.SetFirstPageRecordDelay(kNotWithinTheTestMs);
    window.resize(800, 600);
    const ReadingHistory& history = window.GetReadingHistory();
    EnterReadingIn(window, album, 1);
    QCOMPARE(Reading(window)->GetCurrentPage(), 1);
    QVERIFY(history.GetEntries().isEmpty());
    window.SetFirstPageRecordDelay(50);  // seen long enough now
    QTRY_COMPARE(history.GetEntries().size(), 1);
    QCOMPARE(history.GetEntries()[0].page_index, 1);
    QCOMPARE(history.GetEntries()[0].mode, ReadingHistory::Mode::Reading);
}

void TestMainWindow::foldersChanged_coversOfTheFoldersAbove_madeAgain()
{
    // The program's own operation in a folder (FileActions::FoldersChanged()):
    // the covers of the folders a level or two above it, which can be in it
    // (Vfs::FindCover()), are made again (M31.5, IMP 的觀察 2: kept until F5,
    // of an image deleted, say). Those changed by other programs: M34.
    const QString series = Data(QStringLiteral("系列"));
    const QString volume = series + QStringLiteral("/第1卷");
    const QString chapter = volume + QStringLiteral("/第1話");
    CreateImages(chapter, {QStringLiteral("001.png"), QStringLiteral("002.png")});
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    QSignalSpy changed(&window.GetThumbnailService(), &ThumbnailService::ThumbnailChanged);
    const auto made = [&changed](const QString& folder) {
        return std::any_of(changed.cbegin(), changed.cend(),
                           [&folder](const QList<QVariant>& args) {
                               return args.at(0).value<VfsPath>() == VfsPath{folder, QString()};
                           });
    };
    NavigateAndWait(window, series);
    ShowWithFocusInList(window);
    QTRY_VERIFY(made(volume));  // its cover, from 第1話
    changed.clear();
    emit window.GetFileActions().FoldersChanged({chapter});
    QTRY_VERIFY(made(volume));
}

void TestMainWindow::readingHistory_lastPageShown_recordedReadToTheEndUntilTurnedBack()
{
    // docs/milestones/M30-startup-history.md, M30-15: the last page shown,
    // read to the end; turned back, not any more.
    const QString album = Data(QStringLiteral("畫冊"));
    CreateImages(album,
                 {QStringLiteral("001.png"), QStringLiteral("002.png"), QStringLiteral("003.png")});
    MainWindow window(*settings_, paths_);
    window.SetFirstPageRecordDelay(kNotWithinTheTestMs);
    window.resize(800, 600);
    const ReadingHistory& history = window.GetReadingHistory();
    EnterPreviewIn(window, album, 0);
    QSignalSpy shown(Preview(window), &PreviewPanel::PageShown);

    Preview(window)->NextPage();
    QVERIFY(shown.wait());
    QCOMPARE(history.GetEntries().size(), 1);
    QVERIFY(!history.GetEntries()[0].finished);
    Preview(window)->NextPage();
    QVERIFY(shown.wait());
    QCOMPARE(history.GetEntries()[0].page_index, 2);
    QVERIFY(history.GetEntries()[0].finished);
    Preview(window)->PreviousPage();
    QVERIFY(shown.wait());
    QCOMPARE(history.GetEntries()[0].page_index, 1);
    QVERIFY(!history.GetEntries()[0].finished);
}

void TestMainWindow::readingHistory_doublePageLastSpread_recordedReadToTheEnd()
{
    // M30-15: in the double page, the spread with the last page: read to the
    // end, though the page recorded is its first (M13).
    const QString album = Data(QStringLiteral("雙頁"));
    CreateUprightImages(
        album, {QStringLiteral("001.png"), QStringLiteral("002.png"), QStringLiteral("003.png")});
    settings_->SetDoublePage(true);
    MainWindow window(*settings_, paths_);
    window.SetFirstPageRecordDelay(kNotWithinTheTestMs);
    window.resize(800, 600);
    const ReadingHistory& history = window.GetReadingHistory();
    EnterPreviewIn(window, album, 0);  // the cover alone
    QSignalSpy shown(Preview(window), &PreviewPanel::PageShown);

    Preview(window)->NextPage();  // 002.png beside 003.png
    QVERIFY(shown.wait());
    QCOMPARE(history.GetEntries().size(), 1);
    QCOMPARE(history.GetEntries()[0].page_index, 1);
    QVERIFY(history.GetEntries()[0].finished);
}

void TestMainWindow::readingHistory_readingModeAtTheEnd_recordedReadToTheEnd()
{
    // M30-15: the reading mode at the end of the book, its last page short:
    // the page at the middle of the view the one before it, read to the end
    // all the same; up from the end again, not any more.
    const QString album = Data(QStringLiteral("畫冊"));
    CreateUprightImages(album, {QStringLiteral("001.png"), QStringLiteral("002.png")});
    QImage strip(300, 20, QImage::Format_RGB32);
    strip.fill(Qt::darkCyan);
    QVERIFY(strip.save(album + QStringLiteral("/003.png"), "PNG"));
    MainWindow window(*settings_, paths_);
    window.SetFirstPageRecordDelay(kNotWithinTheTestMs);
    window.resize(800, 600);
    const ReadingHistory& history = window.GetReadingHistory();
    EnterReadingIn(window, album, 0);
    // Down by the wheel, not a jump (End's goes to the last page): the page
    // at the middle of the view is the current one.
    QWidget* view = Reading(window)->viewport();
    const QPointF at(view->width() / 2.0, view->height() / 2.0);
    const auto wheel = [view, &at](int delta) {
        QWheelEvent event(at, view->mapToGlobal(at), QPoint(), QPoint(0, delta), Qt::NoButton,
                          Qt::NoModifier, Qt::NoScrollPhase, false);
        QApplication::sendEvent(view, &event);
    };
    for (int step = 0; step < 200 && !Reading(window)->IsAtTheEnd(); ++step) {
        wheel(-QWheelEvent::DefaultDeltasPerStep);
    }
    QVERIFY(Reading(window)->IsAtTheEnd());
    QTRY_COMPARE(Reading(window)->GetCurrentPage(), 1);
    QTRY_VERIFY(!history.GetEntries().isEmpty() && history.GetEntries()[0].finished);
    QCOMPARE(history.GetEntries()[0].page_index, 1);

    wheel(QWheelEvent::DefaultDeltasPerStep);
    QTRY_VERIFY(!history.GetEntries()[0].finished);
}

void TestMainWindow::readingHistory_openedImage_isRecordedOnceItsFolderIsListed()
{
    // An image opened from the command line is shown before its folder is
    // listed: its place among the pages comes then.
    const QString album = Data(QStringLiteral("畫冊"));
    CreateImages(album, {QStringLiteral("001.png"), QStringLiteral("002.png")});
    MainWindow window(*settings_, paths_);
    QSignalSpy finished(&window, &MainWindow::LoadingFinished);

    window.OpenPaths({album + QStringLiteral("/002.png")});
    QVERIFY(finished.wait());

    // Seen a while (the page shown as it opens, M30-08): with its place.
    const QList<ReadingHistory::Entry>& entries = window.GetReadingHistory().GetEntries();
    QTRY_COMPARE_WITH_TIMEOUT(entries.size(), 1, 10000);
    QCOMPARE(entries[0].location, (VfsPath{album, QString()}));
    QCOMPARE(entries[0].page_name, QStringLiteral("002.png"));
    QCOMPARE(entries[0].page_index, 1);
    QCOMPARE(entries[0].page_count, 2);
}

void TestMainWindow::readingHistory_pagesTheSliderPassesOver_areNotRecorded()
{
    // Going to a page (Ctrl+G): the pages the handle passes over are not
    // read; the page gone to with Enter is.
    const QString album = Data(QStringLiteral("畫冊"));
    QStringList names;
    for (int i = 1; i <= 10; ++i) {
        names << QStringLiteral("%1.png").arg(i, 3, 10, QLatin1Char('0'));
    }
    CreateImages(album, names);
    MainWindow window(*settings_, paths_);
    window.SetFirstPageRecordDelay(kNotWithinTheTestMs);
    window.resize(800, 600);
    EnterPreviewIn(window, album, 0);
    const ReadingHistory& history = window.GetReadingHistory();
    QSlider* slider = Slider(window);

    QTest::keyClick(Preview(window), Qt::Key_G, Qt::ControlModifier);
    QVERIFY(slider->hasFocus());
    QTest::keyClick(slider, Qt::Key_End);
    QTest::keyClick(slider, Qt::Key_Escape);
    QVERIFY(history.GetEntries().isEmpty());  // the first page itself not yet (M30-08)

    QSignalSpy shown(Preview(window), &PreviewPanel::PageShown);
    QTest::keyClick(Preview(window), Qt::Key_G, Qt::ControlModifier);
    QTest::keyClick(slider, Qt::Key_5);
    QTest::keyClick(slider, Qt::Key_Return);
    QVERIFY(shown.count() > 0 || shown.wait());
    QCOMPARE(history.GetEntries()[0].page_name, QStringLiteral("005.png"));
    QCOMPARE(history.GetEntries()[0].page_index, 4);
}

void TestMainWindow::readingHistory_thumbnailMode_recordsNothing()
{
    const QString album = Data(QStringLiteral("畫冊"));
    CreateImages(album, {QStringLiteral("001.png"), QStringLiteral("002.png")});
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    NavigateAndWait(window, album);
    ShowWithFocusInList(window);
    QTest::keyClick(List(window), Qt::Key_Right);
    NavigateAndWait(window, Data(QStringLiteral("作品A")));

    QVERIFY(window.GetReadingHistory().GetEntries().isEmpty());
}

void TestMainWindow::readingHistory_leavingMovingOnOrClosing_writesAtOnce()
{
    // Written a few seconds after a page is turned, and at once when the
    // preview mode is left, the next volume is gone to or the window closes.
    const QString first = Data(QStringLiteral("畫冊/第1卷"));
    const QString second = Data(QStringLiteral("畫冊/第2卷"));
    CreateImages(first,
                 {QStringLiteral("001.png"), QStringLiteral("002.png"), QStringLiteral("003.png")});
    CreateImages(second, {QStringLiteral("001.png"), QStringLiteral("002.png")});
    const QString file = paths_.GetDataDir() + QStringLiteral("/history.json");
    // The newest entry written: its folder and page.
    const auto written = [&file] {
        QFile saved(file);
        if (!saved.open(QIODevice::ReadOnly)) {
            return QStringList();
        }
        const QJsonObject entry = QJsonDocument::fromJson(saved.readAll())
                                      .object()[QStringLiteral("entries")]
                                      .toArray()[0]
                                      .toObject();
        return QStringList{
            entry[QStringLiteral("location")].toObject()[QStringLiteral("host")].toString(),
            entry[QStringLiteral("page_name")].toString()};
    };
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    // A page turned each time: the page shown as a book opens is not
    // recorded (docs/milestones/M30-startup-history.md, M30-08).
    QSignalSpy shown(Preview(window), &PreviewPanel::PageShown);
    const auto turn = [&] {
        const qsizetype before = shown.count();
        Preview(window)->NextPage();
        return QTest::qWaitFor([&] { return shown.count() > before; });
    };
    EnterPreviewIn(window, first, 0);
    QVERIFY(turn());
    QVERIFY(window.GetReadingHistory().IsSavePending());
    QVERIFY(!QFileInfo::exists(file));  // not at once

    QTest::keyClick(Preview(window), Qt::Key_Escape);  // back to the thumbnails
    QVERIFY(!window.IsPreviewMode());
    QCOMPARE(written(), (QStringList{first, QStringLiteral("002.png")}));

    EnterPreviewIn(window, first, 1);
    QVERIFY(turn());
    QCOMPARE(written(), (QStringList{first, QStringLiteral("002.png")}));
    QSignalSpy moved(&window.GetNavigator(), &ContentNavigator::LocationChanged);
    const qsizetype before = shown.count();
    Preview(window)->NextFolder();
    QVERIFY(moved.wait());
    QCOMPARE(written(), (QStringList{first, QStringLiteral("003.png")}));

    QTRY_VERIFY(shown.count() > before);  // the first page of the next volume
    QVERIFY(turn());
    QVERIFY(window.GetReadingHistory().IsSavePending());
    QVERIFY(window.close());
    QCOMPARE(written(), (QStringList{second, QStringLiteral("002.png")}));
}

void TestMainWindow::readingHistory_savedBefore_isLoaded()
{
    const QString album = Data(QStringLiteral("畫冊"));
    {
        ReadingHistory history(paths_.GetDataDir() + QStringLiteral("/history.json"));
        history.Load();
        history.Update(VfsPath{album, QString()}, QStringLiteral("007.png"), 6, 20);
    }

    MainWindow window(*settings_, paths_);

    const QList<ReadingHistory::Entry>& entries = window.GetReadingHistory().GetEntries();
    QCOMPARE(entries.size(), 1);
    QCOMPARE(entries[0].location, (VfsPath{album, QString()}));
    QCOMPARE(entries[0].page_name, QStringLiteral("007.png"));
}

void TestMainWindow::historyMenu_entries_showNamesAndPagesNewestFirst()
{
    // docs/milestones/M10-progress-diagnostics.md, 閱讀歷史的選單: the newest
    // first, numbered for the keys, with the page read to.
    MainWindow window(*settings_, paths_);
    ReadingHistory& history = window.GetReadingHistory();
    history.Update(VfsPath{QStringLiteral("D:/漫畫/作品A/第01卷.zip"), QString()},
                   QStringLiteral("180.jpg"), 179, 180);
    history.Update(VfsPath{QStringLiteral("D:/漫畫/作品A/第02卷.zip"), QString()},
                   QStringLiteral("045.jpg"), 44, 180);
    history.Update(
        VfsPath{QStringLiteral("D:/漫畫/作品A/第03卷.zip"), QStringLiteral("作品A 第03巻")},
        QStringLiteral("012.jpg"), 11, 200);
    // A name with "&" shows as it is, not as a key.
    history.Update(VfsPath{QStringLiteral("D:/漫畫/Tom & Jerry"), QString()},
                   QStringLiteral("1.jpg"), 0, 8);

    QCOMPARE(window.findChild<QMenu*>(QStringLiteral("menuHistory"))->title(),
             QStringLiteral("Hi&story"));
    // The whole history and clearing it below them (docs/milestones/
    // M30-startup-history.md, 設計重點 3.2), asked first since then.
    QCOMPARE(OpenHistoryMenu(window), (QStringList{
                                          QStringLiteral("&1 Tom && Jerry\t1 / 8"),
                                          QStringLiteral("&2 作品A 第03巻\t12 / 200"),
                                          QStringLiteral("&3 第02卷.zip\t45 / 180"),
                                          QStringLiteral("&4 第01卷.zip\t180 / 180"),
                                          QStringLiteral("-"),
                                          QStringLiteral("Reading History &Manager…"),
                                          QStringLiteral("&Clear Reading History…"),
                                      }));
    // The whole path when the mouse is over an item.
    const auto* menu = window.findChild<QMenu*>(QStringLiteral("menuHistory"));
    QVERIFY(menu->toolTipsVisible());
    QCOMPARE(menu->actions().at(1)->toolTip(),
             (VfsPath{QStringLiteral("D:/漫畫/作品A/第03卷.zip"), QStringLiteral("作品A 第03巻")}
                  .ToDisplayString()));
    // Ten at most, the newest: the tenth is 0. The whole history has the
    // rest (M30: kept to 200 by default).
    for (int i = 5; i <= 12; ++i) {
        history.Update(VfsPath{QStringLiteral("D:/漫畫/卷%1").arg(i), QString()},
                       QStringLiteral("1.jpg"), 0, 8);
    }
    QCOMPARE(history.GetEntries().size(), 12);
    const QStringList texts = OpenHistoryMenu(window);
    QCOMPARE(texts.size(), kRecentHistoryEntries + 3);
    QCOMPARE(texts.at(0), QStringLiteral("&1 卷12\t1 / 8"));
    QVERIFY2(texts.at(9).startsWith(QLatin1String("&0 ")), qPrintable(texts.at(9)));
    QCOMPARE(texts.at(9), QStringLiteral("&0 作品A 第03巻\t12 / 200"));
    QCOMPARE(texts.at(10), QStringLiteral("-"));
}

void TestMainWindow::historyMenu_sameNames_showTheFolderAbove()
{
    MainWindow window(*settings_, paths_);
    ReadingHistory& history = window.GetReadingHistory();
    history.Update(VfsPath{QStringLiteral("D:/漫畫/作品A/第01卷"), QString()},
                   QStringLiteral("1.jpg"), 0, 20);
    history.Update(VfsPath{QStringLiteral("D:/漫畫/作品B/第01卷"), QString()},
                   QStringLiteral("1.jpg"), 4, 20);
    history.Update(VfsPath{QStringLiteral("D:/漫畫/作品B/第02卷"), QString()},
                   QStringLiteral("1.jpg"), 0, 20);

    const QString separator = QDir::toNativeSeparators(QStringLiteral("/"));
    QCOMPARE(OpenHistoryMenu(window).mid(0, 3),
             (QStringList{
                 QStringLiteral("&1 第02卷\t1 / 20"),
                 QStringLiteral("&2 作品B%1第01卷\t5 / 20").arg(separator),
                 QStringLiteral("&3 作品A%1第01卷\t1 / 20").arg(separator),
             }));
}

void TestMainWindow::historyMenu_empty_saysSoAndCannotBeCleared()
{
    MainWindow window(*settings_, paths_);

    QCOMPARE(OpenHistoryMenu(window),
             (QStringList{QStringLiteral("No Reading History"), QStringLiteral("-"),
                          QStringLiteral("Reading History &Manager…"),
                          QStringLiteral("&Clear Reading History…")}));
    const QList<QAction*> actions =
        window.findChild<QMenu*>(QStringLiteral("menuHistory"))->actions();
    QVERIFY(!actions.first()->isEnabled());
    QVERIFY(actions.at(2)->isEnabled());  // the window, empty
    QVERIFY(!actions.last()->isEnabled());
}

void TestMainWindow::historyMenu_entry_opensItsPageInThePreviewMode()
{
    const QString album = Data(QStringLiteral("畫冊"));
    CreateImages(album,
                 {QStringLiteral("001.png"), QStringLiteral("002.png"), QStringLiteral("003.png")});
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    NavigateAndWait(window, Data(QStringLiteral("作品A")));
    window.GetReadingHistory().Update(VfsPath{album, QString()}, QStringLiteral("002.png"), 1, 3);
    QSignalSpy finished(&window, &MainWindow::LoadingFinished);

    TriggerHistoryItem(window, 0);
    QVERIFY(finished.wait());

    QVERIFY(window.IsPreviewMode());
    QCOMPARE(window.GetNavigator().GetLocation(), (VfsPath{album, QString()}));
    QCOMPARE(Preview(window)->GetPagePath().GetName(), QStringLiteral("002.png"));
    QCOMPARE(Preview(window)->GetPageIndex(), 1);
    // Back goes where it was.
    QVERIFY(window.GetNavigator().CanGoBack());
}

void TestMainWindow::historyMenu_entryWhileReadingAnother_opensItsPage()
{
    const QString first = Data(QStringLiteral("畫冊/第1卷"));
    const QString second = Data(QStringLiteral("畫冊/第2卷"));
    CreateImages(first, {QStringLiteral("001.png"), QStringLiteral("002.png")});
    CreateImages(second,
                 {QStringLiteral("001.png"), QStringLiteral("002.png"), QStringLiteral("003.png")});
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    window.GetReadingHistory().Update(VfsPath{second, QString()}, QStringLiteral("003.png"), 2, 3);
    EnterPreviewIn(window, first, 0);
    QSignalSpy shown(Preview(window), &PreviewPanel::PageShown);
    Preview(window)->NextPage();  // now the newest (a page turned, M30-08)
    QTRY_COMPARE(window.GetReadingHistory().GetEntries().first().location,
                 (VfsPath{first, QString()}));
    QSignalSpy finished(&window, &MainWindow::LoadingFinished);

    TriggerHistoryItem(window, 1);  // 第2卷
    QVERIFY(finished.wait());

    QVERIFY(window.IsPreviewMode());
    QCOMPARE(window.GetNavigator().GetLocation(), (VfsPath{second, QString()}));
    QCOMPARE(Preview(window)->GetPagePath().GetName(), QStringLiteral("003.png"));
    // The page it opens at, seen a while (M30-08): the newest again.
    QTRY_COMPARE_WITH_TIMEOUT(window.GetReadingHistory().GetEntries().first().location,
                              (VfsPath{second, QString()}), 10000);
}

void TestMainWindow::historyMenu_pageGone_opensThePageAtItsPlace()
{
    // The page read last was renamed or deleted: the page now at its place.
    const QString album = Data(QStringLiteral("畫冊"));
    CreateImages(album,
                 {QStringLiteral("001.png"), QStringLiteral("002.png"), QStringLiteral("003.png")});
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    window.GetReadingHistory().Update(VfsPath{album, QString()}, QStringLiteral("002b.png"), 1, 3);
    QSignalSpy finished(&window, &MainWindow::LoadingFinished);

    TriggerHistoryItem(window, 0);
    QVERIFY(finished.wait());

    QVERIFY(window.IsPreviewMode());
    QCOMPARE(Preview(window)->GetPagePath().GetName(), QStringLiteral("002.png"));
    QVERIFY(window.GetErrorCenter().GetErrors().isEmpty());  // the name gone is not tried
}

void TestMainWindow::historyMenu_bookReadToTheEnd_opensAtTheFirstPage()
{
    // docs/milestones/M30-startup-history.md, M30-15: read to the end, it
    // opens again from its first page; the menu says so in place of the page.
    const QString album = Data(QStringLiteral("畫冊"));
    CreateImages(album,
                 {QStringLiteral("001.png"), QStringLiteral("002.png"), QStringLiteral("003.png")});
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    window.GetReadingHistory().Update(VfsPath{album, QString()}, QStringLiteral("003.png"), 2, 3,
                                      ReadingHistory::Mode::Preview, true);
    QVERIFY(OpenHistoryMenu(window).first().endsWith(QStringLiteral("\tFinished")));
    QSignalSpy finished(&window, &MainWindow::LoadingFinished);

    TriggerHistoryItem(window, 0);
    QVERIFY(finished.wait());

    QVERIFY(window.IsPreviewMode());
    QCOMPARE(Preview(window)->GetPagePath().GetName(), QStringLiteral("001.png"));
}

void TestMainWindow::historyMenu_folderWithoutImagesNow_saysSo()
{
    const QString album = Data(QStringLiteral("畫冊"));
    QVERIFY(QDir().mkpath(album));
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    window.GetReadingHistory().Update(VfsPath{album, QString()}, QStringLiteral("002.png"), 1, 3);
    QSignalSpy ready(&window.GetNavigator(), &ContentNavigator::ItemsReady);

    TriggerHistoryItem(window, 0);
    QVERIFY(ready.wait());

    QVERIFY(!window.IsPreviewMode());
    QCOMPARE(window.GetNavigator().GetLocation(), (VfsPath{album, QString()}));
    QCOMPARE(Toasts(window), QStringList{QStringLiteral("There are no images in this folder")});
}

void TestMainWindow::historyMenu_clear_asksAndForgetsTheEntries()
{
    // Asked first since M30 (docs/milestones/M30-startup-history.md, 設計重點
    // 3.3): it may be many entries, and cannot be undone.
    MainWindow window(*settings_, paths_);
    window.GetReadingHistory().Update(VfsPath{Data(QStringLiteral("作品A")), QString()},
                                      QStringLiteral("001.jpg"), 0, 2);
    QCOMPARE(OpenHistoryMenu(window).size(), 4);

    const std::shared_ptr<QString> asked = AnswerNextMessageBox(false);
    Action(window, "actionClearHistory")->trigger();
    QCOMPARE(*asked, QStringLiteral("Clear the one entry of the reading history?"));
    QCOMPARE(window.GetReadingHistory().GetEntries().size(), 1);

    AnswerNextMessageBox(true);
    Action(window, "actionClearHistory")->trigger();
    QVERIFY(window.GetReadingHistory().GetEntries().isEmpty());
    QCOMPARE(OpenHistoryMenu(window).first(), QStringLiteral("No Reading History"));
}

void TestMainWindow::historyMenu_sameNameOnlyPastTheTen_showsTheNameAlone()
{
    // The folder above a name only when the menu has it more than once: one
    // past the ten it lists does not count.
    MainWindow window(*settings_, paths_);
    ReadingHistory& history = window.GetReadingHistory();
    history.Update(VfsPath{QStringLiteral("D:/漫畫/作品B/第01卷"), QString()},
                   QStringLiteral("1.jpg"), 0, 20);
    for (int i = 1; i <= kRecentHistoryEntries - 1; ++i) {
        history.Update(VfsPath{QStringLiteral("D:/漫畫/卷%1").arg(i), QString()},
                       QStringLiteral("1.jpg"), 0, 8);
    }
    history.Update(VfsPath{QStringLiteral("D:/漫畫/作品A/第01卷"), QString()},
                   QStringLiteral("1.jpg"), 0, 20);

    QCOMPARE(OpenHistoryMenu(window).first(), QStringLiteral("&1 第01卷\t1 / 20"));
}

void TestMainWindow::allHistory_key_opensTheWindowOnce()
{
    // docs/milestones/M30-startup-history.md, 設計重點 3.2: Ctrl+H, as the
    // browsers', in the History menu.
    MainWindow window(*settings_, paths_);
    QAction* all = Action(window, "action_global_all_reading_history");
    QVERIFY(all != nullptr);
    QCOMPARE(all->text(), QStringLiteral("Reading History &Manager…"));
    QCOMPARE(all->shortcut(), QKeySequence(QStringLiteral("Ctrl+H")));
    QVERIFY(window.actions().contains(all));  // with the menu bar hidden too
    OpenHistoryMenu(window);
    QVERIFY(window.findChild<QMenu*>(QStringLiteral("menuHistory"))->actions().contains(all));

    all->trigger();
    auto* dialog = window.findChild<ReadingHistoryDialog*>(QStringLiteral("readingHistoryDialog"));
    QVERIFY(dialog != nullptr);
    QVERIFY(dialog->isVisible());
    QVERIFY(!dialog->isModal());
    dialog->close();
    all->trigger();
    QVERIFY(dialog->isVisible());
    QCOMPARE(window.findChildren<ReadingHistoryDialog*>().size(), 1);
}

void TestMainWindow::allHistory_entryOpened_opensItsPageAndCloses()
{
    const QString album = Data(QStringLiteral("畫冊"));
    CreateImages(album,
                 {QStringLiteral("001.png"), QStringLiteral("002.png"), QStringLiteral("003.png")});
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    NavigateAndWait(window, Data(QStringLiteral("作品A")));
    window.GetReadingHistory().Update(VfsPath{album, QString()}, QStringLiteral("002.png"), 1, 3);
    Action(window, "action_global_all_reading_history")->trigger();
    auto* dialog = window.findChild<ReadingHistoryDialog*>(QStringLiteral("readingHistoryDialog"));
    QVERIFY(dialog != nullptr);
    QSignalSpy finished(&window, &MainWindow::LoadingFinished);

    // The newest chosen as it shows: Open.
    dialog->findChild<QPushButton*>(QStringLiteral("openButton"))->click();
    QVERIFY(!dialog->isVisible());
    QVERIFY(finished.wait());

    // As the menu's entries: its page, in the mode it was read in.
    QVERIFY(window.IsPreviewMode());
    QCOMPARE(window.GetNavigator().GetLocation(), (VfsPath{album, QString()}));
    QCOMPARE(Preview(window)->GetPagePath().GetName(), QStringLiteral("002.png"));
}

void TestMainWindow::readingHistory_limitOfTheSettings_appliedBeforeLoading()
{
    // docs/milestones/M30-startup-history.md, 設計重點 3.1: as many of the
    // file's entries as set kept (the default, 200, would drop them).
    QJsonArray entries;
    for (int i = 0; i < 250; ++i) {
        entries.append(QJsonObject{
            {QStringLiteral("location"),
             QJsonObject{{QStringLiteral("host"), QStringLiteral("D:/漫畫/卷%1").arg(i)},
                         {QStringLiteral("inner"), QString()}}},
            {QStringLiteral("page_name"), QStringLiteral("1.jpg")},
            {QStringLiteral("page_index"), 0},
            {QStringLiteral("total_pages"), 8},
        });
    }
    QVERIFY(QDir().mkpath(paths_.GetDataDir()));
    QFile file(QDir(paths_.GetDataDir()).filePath(QStringLiteral("history.json")));
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write(QJsonDocument(QJsonObject{{QStringLiteral("version"), QStringLiteral("1.0")},
                                         {QStringLiteral("entries"), entries}})
                   .toJson());
    file.close();
    settings_->SetReadingHistoryLimit(500);

    MainWindow window(*settings_, paths_);

    QCOMPARE(window.GetReadingHistory().GetMaxEntries(), 500);
    QCOMPARE(window.GetReadingHistory().GetEntries().size(), 250);
}

void TestMainWindow::readingHistory_limitLowered_appliedOnceTheSettingsClose()
{
    // Not as the slider moves: a lower count passed on the way would drop
    // the entries past it (設計重點 3.1).
    MainWindow window(*settings_, paths_);
    ReadingHistory& history = window.GetReadingHistory();
    for (int i = 1; i <= 12; ++i) {
        history.Update(VfsPath{QStringLiteral("D:/漫畫/卷%1").arg(i), QString()},
                       QStringLiteral("1.jpg"), 0, 8);
    }
    QCOMPARE(history.GetMaxEntries(), 200);

    qsizetype while_open = -1;
    ChangeSettings(window, [&history, &while_open](QWidget& dialog) {
        auto* slider = dialog.findChild<QSlider*>(QStringLiteral("readingHistoryLimitSlider"));
        QVERIFY(slider != nullptr);
        slider->setValue(slider->minimum());  // 10
        while_open = history.GetEntries().size();
    });

    QCOMPARE(while_open, 12);
    QCOMPARE(settings_->GetReadingHistoryLimit(), 10);
    QCOMPARE(history.GetMaxEntries(), 10);
    QCOMPARE(history.GetEntries().size(), 10);
    QCOMPARE(history.GetEntries().last().location.host, QStringLiteral("D:/漫畫/卷3"));
}

void TestMainWindow::thumbnails_bookReadLast_showsThePageReadTo()
{
    // docs/milestones/M10-progress-diagnostics.md, 縮圖上的標示: the book read
    // last, as the pages are turned; when another is read, that one.
    const QString first = Data(QStringLiteral("畫冊/第1卷"));
    const QString second = Data(QStringLiteral("畫冊/第2卷"));
    CreateImages(first,
                 {QStringLiteral("001.png"), QStringLiteral("002.png"), QStringLiteral("003.png")});
    CreateImages(second, {QStringLiteral("001.png"), QStringLiteral("002.png")});
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    const auto label = [&window](int row) {
        const QAbstractItemModel* model = List(window)->model();
        return model->data(model->index(row, 0), ThumbnailModel::ReadingRole).toString();
    };

    // A page turned each time: the page shown as a book opens is not
    // recorded (docs/milestones/M30-startup-history.md, M30-08).
    QSignalSpy shown(Preview(window), &PreviewPanel::PageShown);
    EnterPreviewIn(window, first, 0);
    qsizetype before = shown.count();
    Preview(window)->NextPage();
    QTRY_VERIFY(shown.count() > before);
    QTest::keyClick(Preview(window), Qt::Key_Escape);
    NavigateAndWait(window, Data(QStringLiteral("畫冊")));
    QCOMPARE(label(0), QStringLiteral("2 / 3"));
    QVERIFY(label(1).isEmpty());

    EnterPreviewIn(window, second, 1);
    before = shown.count();
    Preview(window)->PreviousPage();
    QTRY_VERIFY(shown.count() > before);
    QTest::keyClick(Preview(window), Qt::Key_Escape);
    NavigateAndWait(window, Data(QStringLiteral("畫冊")));
    QVERIFY(label(0).isEmpty());
    QCOMPARE(label(1), QStringLiteral("1 / 2"));

    OpenHistoryMenu(window);
    AnswerNextMessageBox(true);  // asked first since M30
    Action(window, "actionClearHistory")->trigger();
    QVERIFY(label(1).isEmpty());
}

void TestMainWindow::toasts_folderNoLongerInItsParent_saysSoInBothModes()
{
    // M9.5-R2: renamed elsewhere while it is shown, the folder is not among
    // those of its parent; not "the last folder".
    const QString first = Data(QStringLiteral("畫冊/第1卷"));
    CreateImages(first, {QStringLiteral("001.png"), QStringLiteral("002.png")});
    CreateImages(Data(QStringLiteral("畫冊/第2卷")), {QStringLiteral("001.png")});
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    NavigateAndWait(window, first);
    ShowWithFocusInList(window);
    const QString renamed = Data(QStringLiteral("畫冊/第1卷（改名）"));
    // Once the thumbnails have let the files go. QTRY_VERIFY() evaluates
    // again once true: the rename is done once.
    const auto rename = [](const QString& from, const QString& to) {
        bool done = false;
        QTRY_VERIFY(done || (done = QDir().rename(from, to)));
    };
    rename(first, renamed);
    const QString expected = QStringLiteral("This folder is no longer in the folder above");

    QTest::keyClick(List(window), Qt::Key_Down, Qt::AltModifier);
    QTRY_COMPARE(Toasts(window), QStringList{expected});
    QCOMPARE(window.GetNavigator().GetLocation(), (VfsPath{first, QString()}));

    // The preview mode too, on its page (shown from before the rename).
    rename(renamed, first);
    EnterPreviewIn(window, first, 0);
    rename(first, renamed);
    window.findChild<ToastStack*>()->ClearHints();
    Preview(window)->NextFolder();
    QTRY_COMPARE(Toasts(window), QStringList{expected});
}

void TestMainWindow::imageInfo_ctrlI_showsTheCurrentImageAndFollowsIt()
{
    // docs/milestones/M10-progress-diagnostics.md, 圖片資訊: the current item
    // of the thumbnails, the page in the preview mode; it follows them.
    const QString album = Data(QStringLiteral("畫冊"));
    CreateImages(album, {QStringLiteral("001.png"), QStringLiteral("002.png")});
    QVERIFY(QDir().mkpath(album + QStringLiteral("/子資料夾")));
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    NavigateAndWait(window, album);
    ShowWithFocusInList(window);
    List(window)->setCurrentIndex(List(window)->model()->index(1, 0));  // 001.png
    const auto name_shown = [&window](const QString& name) {
        auto* dialog = window.findChild<ImageInfoDialog*>();
        if (dialog == nullptr) {
            return false;
        }
        return !dialog->IsLoading() &&
               dialog->GetText().startsWith(QStringLiteral("Name: %1\n").arg(name));
    };

    Action(window, "action_global_show_image_info")->trigger();

    auto* dialog = window.findChild<ImageInfoDialog*>();
    QVERIFY(dialog != nullptr);
    QVERIFY(dialog->isVisible());
    QVERIFY(!dialog->isModal());
    QTRY_VERIFY(name_shown(QStringLiteral("001.png")));
    List(window)->setCurrentIndex(List(window)->model()->index(2, 0));
    QTRY_VERIFY(name_shown(QStringLiteral("002.png")));
    List(window)->setCurrentIndex(List(window)->model()->index(0, 0));  // the folder
    QCOMPARE(dialog->GetText(), QStringLiteral("The current item is not an image"));

    // The preview mode: its page, as it is turned.
    QSignalSpy finished(&window, &MainWindow::LoadingFinished);
    window.OpenPaths({album + QStringLiteral("/001.png")});
    QVERIFY(finished.wait());
    QTRY_VERIFY(name_shown(QStringLiteral("001.png")));
    QVERIFY(dialog->GetText().contains(QStringLiteral("File size: ")));  // once listed
    Preview(window)->NextPage();
    QTRY_VERIFY(name_shown(QStringLiteral("002.png")));

    // Closed, it follows nothing; shown again, the image now.
    dialog->close();
    Preview(window)->PreviousPage();
    Action(window, "action_global_show_image_info")->trigger();
    QTRY_VERIFY(name_shown(QStringLiteral("001.png")));
}

void TestMainWindow::imageInfo_action_isForImagesAndInTheMenus()
{
    const QString album = Data(QStringLiteral("畫冊"));
    CreateImages(album, {QStringLiteral("001.png")});
    QVERIFY(QDir().mkpath(album + QStringLiteral("/子資料夾")));
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    NavigateAndWait(window, album);
    QAction* action = Action(window, "action_global_show_image_info");
    QCOMPARE(action->shortcut(), QKeySequence(QStringLiteral("Ctrl+I")));

    List(window)->setCurrentIndex(List(window)->model()->index(0, 0));  // the folder
    QVERIFY(!action->isEnabled());
    List(window)->setCurrentIndex(List(window)->model()->index(1, 0));  // 001.png
    QVERIFY(action->isEnabled());

    // docs/milestones/M10-progress-diagnostics.md, 圖 4.
    QVERIFY(Menu(window, "menuFile")->actions().contains(action));
    const std::unique_ptr<QMenu> on_item(window.CreateContextMenu(true));
    QCOMPARE(on_item->actions().last(), action);
    const std::unique_ptr<QMenu> preview(window.CreatePreviewContextMenu());
    QVERIFY(preview->actions().contains(action));
}

void TestMainWindow::imageInfo_pageInAnArchive_showsTheArchiveAndThePathInIt()
{
    const QString archive = Data(QStringLiteral("第01卷.zip"));
    QFile image(TestImagePath(QStringLiteral("png/rgb.png")));
    QVERIFY(image.open(QIODevice::ReadOnly));
    QFile file(archive);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write(test::WriteZip({test::ZipEntry{.name = "001.png", .data = image.readAll()}}));
    file.close();
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    QSignalSpy finished(&window, &MainWindow::LoadingFinished);
    window.OpenPaths({archive + QStringLiteral("/001.png")});
    QVERIFY(finished.wait());

    Action(window, "action_global_show_image_info")->trigger();

    auto* dialog = window.findChild<ImageInfoDialog*>();
    QTRY_VERIFY(!dialog->IsLoading());
    const QString location = VfsPath{archive, QStringLiteral("001.png")}.ToDisplayString();
    QVERIFY2(dialog->GetText().contains(QStringLiteral("Location: ") + location),
             qPrintable(dialog->GetText()));
    QVERIFY2(dialog->GetText().contains(QStringLiteral("Format: PNG")),
             qPrintable(dialog->GetText()));
}

void TestMainWindow::errorList_ctrlE_showsTheErrorsHereAndFollowsTheLocation()
{
    // docs/milestones/M10-progress-diagnostics.md, 錯誤清單.
    const QString album = Data(QStringLiteral("畫冊"));
    CreateImages(album, {QStringLiteral("001.png")});
    QVERIFY(QFile::copy(TestImagePath(QStringLiteral("broken/jpeg-corrupt.jpg")),
                        album + QStringLiteral("/002.jpg")));
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    auto* list = window.findChild<ErrorListDialog*>();
    QVERIFY(list != nullptr);
    QVERIFY(!list->isVisible());
    QCOMPARE(Action(window, "action_global_show_error_list")->shortcut(),
             QKeySequence(QStringLiteral("Ctrl+E")));
    QVERIFY(Menu(window, "menuView")
                ->actions()
                .contains(Action(window, "action_global_show_error_list")));

    NavigateAndWait(window, album);
    ShowWithFocusInList(window);
    QTRY_COMPARE(list->GetCount(), 1);  // counted while hidden
    Action(window, "action_global_show_error_list")->trigger();

    QVERIFY(list->isVisible());
    QVERIFY(!list->isModal());
    QVERIFY2(list->GetText().contains(QStringLiteral("002.jpg\t")), qPrintable(list->GetText()));
    NavigateAndWait(window, Data(QStringLiteral("作品A")));
    QTRY_COMPARE(list->GetCount(), 3);  // its fake images and archive
    QVERIFY(list->windowTitle().endsWith(QStringLiteral("作品A")));
}

void TestMainWindow::errorList_countInTheStatusBar_opensTheList()
{
    const QString album = Data(QStringLiteral("畫冊"));
    CreateImages(album, {QStringLiteral("001.png")});
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    window.show();
    auto* count = window.findChild<QToolButton*>(QStringLiteral("errorCountButton"));
    NavigateAndWait(window, album);
    QTRY_VERIFY(!window.IsLoading());
    QVERIFY(!count->isVisible());  // none

    NavigateAndWait(window, Data(QStringLiteral("作品A")));  // fake images and archive
    QTRY_VERIFY(count->isVisible());
    QTRY_COMPARE(count->text(), QStringLiteral("3"));
    count->click();

    QVERIFY(window.findChild<ErrorListDialog*>()->isVisible());
}

void TestMainWindow::errorList_doubleClick_goesToTheItemOrThePage()
{
    const QString album = Data(QStringLiteral("畫冊"));
    CreateImages(album, {QStringLiteral("001.png"), QStringLiteral("003.png")});
    QVERIFY(QFile::copy(TestImagePath(QStringLiteral("broken/jpeg-corrupt.jpg")),
                        album + QStringLiteral("/002.jpg")));
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    auto* list = window.findChild<ErrorListDialog*>();
    auto* tree = list->findChild<QTreeWidget*>(QStringLiteral("errors"));
    NavigateAndWait(window, album);
    ShowWithFocusInList(window);
    QTRY_COMPARE(list->GetCount(), 1);
    const VfsPath broken{album + QStringLiteral("/002.jpg"), QString()};

    // The thumbnails: the item is selected.
    emit tree->itemDoubleClicked(tree->topLevelItem(0), 0);
    QVERIFY(window.findChild<ThumbnailPanel*>()->GetCurrentNode() != nullptr);
    QCOMPARE(window.findChild<ThumbnailPanel*>()->GetCurrentNode()->path, broken);

    // The preview mode: its page is shown.
    EnterPreviewIn(window, album, 0);
    emit tree->itemDoubleClicked(tree->topLevelItem(0), 0);
    QVERIFY(window.IsPreviewMode());
    QCOMPARE(Preview(window)->GetPagePath(), broken);
}

void TestMainWindow::errorList_shown_checksTheItemsNotInView()
{
    // The thumbnails are made as they come into view: while the list is
    // shown, the others are checked in the background.
    const QString many = Data(QStringLiteral("很多"));
    QVERIFY(QDir().mkpath(many));
    for (int i = 1; i <= 120; ++i) {
        CreateFile(many + QStringLiteral("/%1.jpg").arg(i, 3, 10, QLatin1Char('0')));
    }
    MainWindow window(*settings_, paths_);
    window.resize(640, 480);
    auto* list = window.findChild<ErrorListDialog*>();
    NavigateAndWait(window, many);
    ShowWithFocusInList(window);
    QTRY_VERIFY(!window.IsLoading());
    QTRY_VERIFY(list->GetCount() > 0);  // the errors reach the list after the thumbnails
    const int in_view = list->GetCount();
    QVERIFY2(in_view < 120, qPrintable(QString::number(in_view)));

    Action(window, "action_global_show_error_list")->trigger();

    QTRY_COMPARE_WITH_TIMEOUT(list->GetCount(), 120, 20000);
    QCOMPARE(list->findChild<QLabel*>(QStringLiteral("summary"))->text(),
             QStringLiteral("120 errors"));
}

void TestMainWindow::errorList_backInAFolderChecked_listsItsErrorsAgain()
{
    // The errors go with the location: back in a folder checked before,
    // those the check found are listed again from the thumbnails kept.
    const QString many = Data(QStringLiteral("很多"));
    QVERIFY(QDir().mkpath(many));
    for (int i = 1; i <= 120; ++i) {
        CreateFile(many + QStringLiteral("/%1.jpg").arg(i, 3, 10, QLatin1Char('0')));
    }
    MainWindow window(*settings_, paths_);
    window.resize(640, 480);
    auto* list = window.findChild<ErrorListDialog*>();
    NavigateAndWait(window, many);
    ShowWithFocusInList(window);
    Action(window, "action_global_show_error_list")->trigger();
    QTRY_COMPARE_WITH_TIMEOUT(list->GetCount(), 120, 20000);
    NavigateAndWait(window, Data(QStringLiteral("作品A")));
    QTRY_COMPARE(list->GetCount(), 3);

    NavigateAndWait(window, many);

    QTRY_COMPARE(list->GetCount(), 120);
}

void TestMainWindow::crashNotice_saysWhereTheDumpIs()
{
    // The last run crashed (docs/milestones/M10-progress-diagnostics.md,
    // 當機傾印): told until clicked.
    MainWindow window(*settings_, paths_);
    window.ShowCrashNotice(QStringLiteral("tsuzuku-20261120-101010.dmp"));
    NavigateAndWait(window, Data(QStringLiteral("作品A")));
    QCOMPARE(Toasts(window).size(), 1);
    QVERIFY2(Toasts(window).first().contains(QStringLiteral("tsuzuku-20261120-101010.dmp")),
             qPrintable(Toasts(window).first()));
}

void TestMainWindow::applySettings_crashDumps_startAndStopWritingThem()
{
    // Applied at once: off, the crash handler main() installed goes; on
    // again, it comes back.
    MainWindow window(*settings_, paths_);
#ifdef Q_OS_WIN
    QVERIFY(CrashHandler::Install(paths_.GetLogDir(), QString()));  // as main() does
    settings_->SetWriteCrashDump(false);
    window.ApplySettings();
    QVERIFY(!CrashHandler::IsInstalled());
    settings_->SetWriteCrashDump(true);
    window.ApplySettings();
    QVERIFY(CrashHandler::IsInstalled());
    CrashHandler::Uninstall();  // the tests go on without it
#else
    settings_->SetWriteCrashDump(false);
    window.ApplySettings();
    QVERIFY(!CrashHandler::IsInstalled());
#endif
}

#ifdef Q_OS_WIN
void TestMainWindow::crashHandler_replacedAsTheWindowGetsTheFocus_isPutBack()
{
    // M10-02: the input method Weasel sets its own filter for the unhandled
    // exceptions when a window gets the focus, and the crashes ended the
    // program without a dump. The window puts the handler back at once
    // (CrashHandler itself within a second).
    MainWindow window(*settings_, paths_);
    window.resize(400, 300);
    QVERIFY(CrashHandler::Install(paths_.GetLogDir(), QString()));  // as main() does
    SetUnhandledExceptionFilter(OtherModulesFilter);

    window.show();
    window.activateWindow();
    QVERIFY(QTest::qWaitForWindowActive(&window));
    QCoreApplication::processEvents();

    const QString replaced_by = CrashHandler::Reinstall();
    CrashHandler::Uninstall();  // the tests go on without it
    QVERIFY2(replaced_by.isEmpty(), qPrintable(replaced_by));
}
#endif

void TestMainWindow::doublePage_statusBar_showsTheSpreadsPagesAndNames()
{
    // docs/milestones/M13-double-page.md, 圖 1: "Pages 2–3 of 5" and both
    // names; the cover alone.
    const QString album = Data(QStringLiteral("雙頁"));
    CreateUprightImages(
        album, {QStringLiteral("001.png"), QStringLiteral("002.png"), QStringLiteral("003.png"),
                QStringLiteral("004.png"), QStringLiteral("005.png")});
    settings_->SetDoublePage(true);
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    const auto* name = window.findChild<ElidedLabel*>(QStringLiteral("pageNameLabel"));
    EnterPreviewIn(window, album, 1);  // 002.png, beside 003.png
    QVERIFY(Preview(window)->IsDoublePage());
    QCOMPARE(PageNumber(window)->text(), QString::fromUtf8("Pages 2–3 of 5"));
    QCOMPARE(name->GetFullText(), QStringLiteral("002.png  003.png"));
    QTest::keyClick(Preview(window), Qt::Key_PageDown);
    QTRY_COMPARE(PageNumber(window)->text(), QString::fromUtf8("Pages 4–5 of 5"));
    QTest::keyClick(Preview(window), Qt::Key_Home);
    QTRY_COMPARE(PageNumber(window)->text(), QStringLiteral("Page 1 of 5"));
    QCOMPARE(name->GetFullText(), QStringLiteral("001.png"));
}

void TestMainWindow::doublePage_keyD_turnsItOnAndSavesTheSetting()
{
    const QString album = Data(QStringLiteral("雙頁"));
    CreateUprightImages(
        album, {QStringLiteral("001.png"), QStringLiteral("002.png"), QStringLiteral("003.png")});
    MainWindow window(*settings_, paths_);
    EnterPreviewIn(window, album, 1);
    QVERIFY(!Preview(window)->IsDoublePage());
    QTest::keyClick(Preview(window), Qt::Key_D);
    QVERIFY(Preview(window)->IsDoublePage());
    QVERIFY(settings_->GetDoublePage());
    QVERIFY(Action(window, "action_preview_mode_toggle_double_page")->isChecked());
    const auto* button = window.findChild<QToolButton*>(QStringLiteral("displayModeButton"));
    QCOMPARE(button->text(), QString::fromUtf8("Fit Window · Double Page"));
    QTest::keyClick(Preview(window), Qt::Key_D);
    QVERIFY(!Preview(window)->IsDoublePage());
    QVERIFY(!settings_->GetDoublePage());
    QCOMPARE(button->text(), QStringLiteral("Fit Window"));
}

void TestMainWindow::doublePage_displayModeMenu_hasTheDoublePageAndTheShift()
{
    // 圖 5: the five display modes (the custom scale since M14), the double
    // page and the shift, then Switch Display Mode. The shift only in the
    // double page; on the cover, it takes the cover's blank page away and
    // back (M30-16).
    const QString album = Data(QStringLiteral("雙頁"));
    CreateUprightImages(
        album, {QStringLiteral("001.png"), QStringLiteral("002.png"), QStringLiteral("003.png")});
    MainWindow window(*settings_, paths_);
    const QList<QAction*> actions =
        window.findChild<QMenu*>(QStringLiteral("menuDisplayMode"))->actions();
    QAction* double_page = Action(window, "action_preview_mode_toggle_double_page");
    QAction* shift = Action(window, "action_preview_mode_shift_page_pairing");
    QAction* shift_after = Action(window, "action_preview_mode_shift_page_pairing_after");
    // M14: the scale typed in, last; M27: shrinking only after the modes,
    // the reading direction and auto-rotate after the shift (圖 4).
    QCOMPARE(actions.size(), 22);
    QCOMPARE(actions.at(4), Action(window, "actionCustomScale"));
    QCOMPARE(actions.at(5), Action(window, "actionShrinkOnly"));
    QVERIFY(actions.at(6)->isSeparator());
    QCOMPARE(actions.at(7), double_page);
    QCOMPARE(actions.at(8), Action(window, "action_preview_mode_toggle_first_page_single"));
    QCOMPARE(actions.at(9), Action(window, "action_preview_mode_toggle_wide_page_single"));
    QCOMPARE(actions.at(10), shift);
    QCOMPARE(actions.at(11), shift_after);   // M13-01
    QVERIFY(actions.at(12)->isSeparator());  // the reading direction's title
    QVERIFY(actions.at(19)->isSeparator());
    QCOMPARE(actions.at(20), Action(window, "action_preview_mode_switch_display_mode"));
    QVERIFY(double_page->isCheckable());

    EnterPreviewIn(window, album, 1);
    QVERIFY(!shift->isEnabled());  // the single page
    QSignalSpy shown(Preview(window), &PreviewPanel::PageShown);
    double_page->trigger();
    QVERIFY(shown.wait());
    QVERIFY(shift->isEnabled());  // beside 003.png
    QVERIFY(shift_after->isEnabled());
    // Ctrl+Shift+D: the blank page after 002.png (M13-01).
    QTest::keyClick(Preview(window), Qt::Key_D, Qt::ControlModifier | Qt::ShiftModifier);
    QTRY_VERIFY(Preview(window)->GetGeometry().IsSlotBlank(1));
    QTest::keyClick(Preview(window), Qt::Key_Home);
    QTRY_COMPARE(Preview(window)->GetPageIndex(), 0);
    QVERIFY(shift->isEnabled());        // the cover's blank page (M30-16)
    QVERIFY(shift_after->isEnabled());  // with the next page
}

void TestMainWindow::doublePage_history_recordsTheFirstPageOfTheSpread()
{
    const QString album = Data(QStringLiteral("雙頁"));
    CreateUprightImages(
        album, {QStringLiteral("001.png"), QStringLiteral("002.png"), QStringLiteral("003.png")});
    settings_->SetDoublePage(true);
    MainWindow window(*settings_, paths_);
    EnterPreviewIn(window, album, 2);  // 003.png, beside 002.png
    QTRY_COMPARE(window.GetReadingHistory().GetEntries().size(), 1);
    const ReadingHistory::Entry& entry = window.GetReadingHistory().GetEntries().first();
    QCOMPARE(entry.page_name, QStringLiteral("002.png"));
    QCOMPARE(entry.page_index, 1);
}

void TestMainWindow::doublePage_contextMenu_onThePageClicked()
{
    // The keys' file operations on the first page of the spread; the context
    // menu's on the page clicked, while it is open.
    const QString album = Data(QStringLiteral("雙頁"));
    CreateUprightImages(
        album, {QStringLiteral("001.png"), QStringLiteral("002.png"), QStringLiteral("003.png")});
    settings_->SetDoublePage(true);
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    EnterPreviewIn(window, album, 1);  // 002.png on the right, 003.png on the left
    QCOMPARE(window.GetFileActions().GetPreviewPage()->name, QStringLiteral("002.png"));
    QWidget* view = Preview(window)->viewport();
    const QPoint left = view->mapToGlobal(QPoint(view->width() / 4, view->height() / 2));
    {
        const std::unique_ptr<QMenu> menu(window.CreatePreviewContextMenu(left));
        QCOMPARE(window.GetFileActions().GetPreviewPage()->name, QStringLiteral("003.png"));
        // The status bar updated meanwhile (sizes read in the background,
        // code review): still the page clicked.
        emit Preview(window)->SpreadsChanged();
        QCOMPARE(window.GetFileActions().GetPreviewPage()->name, QStringLiteral("003.png"));
    }
    QCOMPARE(window.GetFileActions().GetPreviewPage()->name, QStringLiteral("002.png"));
}

void TestMainWindow::doublePage_contextMenuImageInfo_showsThePageClicked()
{
    // M13-04: the image information chosen from the context menu over a page
    // is that page's, also once the menu is closed, until another spread is
    // shown; Ctrl+I's is the first page of the spread. Opening the menu does
    // not change it.
    const QString album = Data(QStringLiteral("雙頁"));
    CreateUprightImages(
        album, {QStringLiteral("001.png"), QStringLiteral("002.png"), QStringLiteral("003.png"),
                QStringLiteral("004.png"), QStringLiteral("005.png")});  // 1 | 2 3 | 4 5
    settings_->SetDoublePage(true);
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    EnterPreviewIn(window, album, 1);  // 002.png on the right, 003.png on the left
    QAction* image_info = Action(window, "action_global_show_image_info");
    const auto name_shown = [&window](const QString& name) {
        auto* dialog = window.findChild<ImageInfoDialog*>();
        return dialog != nullptr && !dialog->IsLoading() &&
               dialog->GetText().startsWith(QStringLiteral("Name: %1\n").arg(name));
    };
    QWidget* view = Preview(window)->viewport();
    const QPoint left = view->mapToGlobal(QPoint(view->width() / 4, view->height() / 2));
    const QPoint right = view->mapToGlobal(QPoint(view->width() * 3 / 4, view->height() / 2));
    const auto info_from_menu = [&window, image_info](QPoint pos) {
        const std::unique_ptr<QMenu> menu(window.CreatePreviewContextMenu(pos));
        image_info->trigger();
    };

    info_from_menu(left);
    QTRY_VERIFY(name_shown(QStringLiteral("003.png")));
    info_from_menu(right);
    QTRY_VERIFY(name_shown(QStringLiteral("002.png")));
    info_from_menu(left);
    QTRY_VERIFY(name_shown(QStringLiteral("003.png")));
    // Another menu, for something else: still 003.png.
    {
        const std::unique_ptr<QMenu> menu(window.CreatePreviewContextMenu(right));
        QVERIFY(name_shown(QStringLiteral("003.png")));
    }
    QVERIFY(name_shown(QStringLiteral("003.png")));

    // Ctrl+I: the first page of the spread.
    image_info->trigger();
    QTRY_VERIFY(name_shown(QStringLiteral("002.png")));

    // Another spread: its first page; back, the first page again.
    info_from_menu(left);
    QTRY_VERIFY(name_shown(QStringLiteral("003.png")));
    Preview(window)->NextPage();  // the window open has the keys
    QTRY_VERIFY(name_shown(QStringLiteral("004.png")));
    Preview(window)->PreviousPage();
    QTRY_VERIFY(name_shown(QStringLiteral("002.png")));

    // Paired otherwise, the page not shown any more (the single page, D):
    // the page shown.
    // The spread shown, not only gone to: the image information follows the
    // page gone to at once, the spread is shown once its pages are read; on a
    // busy machine the menu was still over the spread before (M19, Linux).
    QTRY_COMPARE(Preview(window)->GetPageAt(view->mapFromGlobal(left)), 2);  // 003.png
    info_from_menu(left);
    QTRY_VERIFY(name_shown(QStringLiteral("003.png")));
    Preview(window)->SetDoublePage(false);
    QTRY_VERIFY(name_shown(QStringLiteral("002.png")));
}

void TestMainWindow::doublePage_contextMenuWhilePagesListedAgain_imageInfoOfThePageClicked()
{
    // M23 (the full review): the pages listed again while the menu is open
    // (F5, a file operation done meanwhile), two pages before the others now:
    // the page clicked was kept by its place in the list, and the image
    // information showed the page now there.
    const QString album = Data(QStringLiteral("雙頁"));
    CreateUprightImages(
        album, {QStringLiteral("001.png"), QStringLiteral("002.png"), QStringLiteral("003.png"),
                QStringLiteral("004.png"), QStringLiteral("005.png")});  // 1 | 2 3 | 4 5
    settings_->SetDoublePage(true);
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    EnterPreviewIn(window, album, 1);  // 002.png on the right, 003.png on the left
    QAction* image_info = Action(window, "action_global_show_image_info");
    QWidget* view = Preview(window)->viewport();
    const QPoint left = view->mapToGlobal(QPoint(view->width() / 4, view->height() / 2));
    {
        const std::unique_ptr<QMenu> menu(window.CreatePreviewContextMenu(left));
        CreateUprightImages(album, {QStringLiteral("000a.png"), QStringLiteral("000b.png")});
        QSignalSpy ready(&window.GetNavigator(), &ContentNavigator::ItemsReady);
        Action(window, "action_global_refresh")->trigger();
        QVERIFY(ready.wait());
        QCOMPARE(Preview(window)->GetPagePath().GetName(), QStringLiteral("002.png"));
        image_info->trigger();
    }
    QTRY_VERIFY(IsImageInfoOf(window, QStringLiteral("003.png")));
}

void TestMainWindow::doublePage_pageSlider_aPositionForEachSpread()
{
    // The double page (M13, 頁面滑桿與跳頁時的縮圖): a position for each
    // spread, as the pages are read; dragged, the number is the spread's.
    const QString album = Data(QStringLiteral("雙頁"));
    CreateUprightImages(
        album, {QStringLiteral("001.png"), QStringLiteral("002.png"), QStringLiteral("003.png"),
                QStringLiteral("004.png"), QStringLiteral("005.png")});  // 1 | 2 3 | 4 5
    settings_->SetDoublePage(true);
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    EnterPreviewIn(window, album, 1);
    QSlider* slider = Slider(window);
    QCOMPARE(slider->minimum(), 1);
    QCOMPARE(slider->maximum(), 3);
    QCOMPARE(slider->value(), 2);
    QVERIFY(slider->isEnabled());
    QTest::keyClick(Preview(window), Qt::Key_PageDown);
    QTRY_COMPARE(slider->value(), 3);

    // Dragged, the number of the spread it is at; let go, that spread.
    slider->setSliderDown(true);
    slider->setSliderPosition(1);
    QCOMPARE(PageNumber(window)->text(), QStringLiteral("Page 1 of 5"));
    slider->setSliderPosition(2);
    QCOMPARE(PageNumber(window)->text(), QString::fromUtf8("Pages 2–3 of 5"));
    QSignalSpy shown(Preview(window), &PreviewPanel::PageShown);
    slider->setSliderDown(false);
    QCOMPARE(Preview(window)->GetPageIndex(), 1);
    QVERIFY(shown.wait());
    QCOMPARE(slider->value(), 2);
    QCOMPARE(PageNumber(window)->text(), QString::fromUtf8("Pages 2–3 of 5"));

    // Paired again (a blank page before page 2): as many positions as spreads.
    QTest::keyClick(Preview(window), Qt::Key_D, Qt::ShiftModifier);
    QCOMPARE(slider->maximum(), int(Preview(window)->GetSpreads().size()));
    QCOMPARE(slider->maximum(), 4);
    QCOMPARE(slider->value(), Preview(window)->GetSpreadIndex() + 1);

    // Off: a position for each page again.
    QTest::keyClick(Preview(window), Qt::Key_D);
    QVERIFY(!Preview(window)->IsDoublePage());
    QCOMPARE(slider->maximum(), 5);
    QCOMPARE(slider->value(), 2);
}

void TestMainWindow::doublePage_goToPage_thumbnailClicked_goesToItsSpread()
{
    const QString album = Data(QStringLiteral("雙頁"));
    QStringList names;
    for (int i = 1; i <= 12; ++i) {
        names << QStringLiteral("%1.png").arg(i, 3, 10, QLatin1Char('0'));
    }
    CreateUprightImages(album, names);  // 1 | 2 3 | 4 5 | ...
    settings_->SetDoublePage(true);
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    EnterPreviewIn(window, album, 0);
    PageSliderPreview* strip = SliderThumbnails(window);
    const auto* page_name = window.findChild<ElidedLabel*>(QStringLiteral("pageNameLabel"));
    QTest::keyClick(Preview(window), Qt::Key_G, Qt::ControlModifier);
    QVERIFY2(page_name->GetFullText().startsWith(QLatin1String("Click a thumbnail, Enter: Go   ")),
             qPrintable(page_name->GetFullText()));
    const int middle = int(strip->GetPlaces().size() / 2);
    QCOMPARE(strip->GetPlaceText(middle + 2), QString::fromUtf8("4–5"));
    QTest::mouseClick(window.windowHandle(), Qt::LeftButton, Qt::NoModifier,
                      strip->mapTo(&window, strip->GetPlaceRect(middle + 2).center()));
    QVERIFY(!strip->isVisible());
    QCOMPARE(PageNumber(window)->text(), QString::fromUtf8("Pages 4–5 of 12"));
}

void TestMainWindow::doublePage_goToPage_keysMoveBySpreadsDigitsAreAPageNumber()
{
    const QString album = Data(QStringLiteral("雙頁"));
    QStringList names;
    for (int i = 1; i <= 30; ++i) {
        names << QStringLiteral("%1.png").arg(i, 3, 10, QLatin1Char('0'));
    }
    CreateUprightImages(album, names);  // 1 | 2 3 | ... | 28 29 | 30: 16 spreads
    settings_->SetDoublePage(true);
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    EnterPreviewIn(window, album, 0);
    QSlider* slider = Slider(window);
    const auto* page_name = window.findChild<ElidedLabel*>(QStringLiteral("pageNameLabel"));
    QTest::keyClick(Preview(window), Qt::Key_G, Qt::ControlModifier);
    QVERIFY(slider->hasFocus());
    QVERIFY2(page_name->GetFullText().contains(QLatin1String("spread")),
             qPrintable(page_name->GetFullText()));
    // The thumbnails: a place for each spread.
    PageSliderPreview* thumbnails = SliderThumbnails(window);
    QVERIFY(thumbnails->isVisible());
    const int middle = int(thumbnails->GetPlaces().size() / 2);
    QCOMPARE(thumbnails->GetPlaceText(middle), QStringLiteral("1"));
    QCOMPARE(thumbnails->GetPlaceText(middle + 1), QString::fromUtf8("2–3"));
    QCOMPARE(thumbnails->GetPageRects(middle + 1).size(), 2);

    const auto press = [slider](Qt::Key key) {
        QTest::keyClick(slider, key);
    };
    press(Qt::Key_Right);  // a spread on
    QCOMPARE(slider->sliderPosition(), 2);
    QCOMPARE(PageNumber(window)->text(), QString::fromUtf8("Pages 2–3 of 30"));
    QCOMPARE(thumbnails->GetTarget(), 1);
    press(Qt::Key_PageDown);  // ten
    QCOMPARE(slider->sliderPosition(), 12);
    QCOMPARE(PageNumber(window)->text(), QString::fromUtf8("Pages 22–23 of 30"));
    press(Qt::Key_End);
    QCOMPARE(slider->sliderPosition(), 16);
    QCOMPARE(PageNumber(window)->text(), QStringLiteral("Page 30 of 30"));
    // Digits make a page number: to the spread holding it.
    press(Qt::Key_Home);
    press(Qt::Key_9);
    QCOMPARE(slider->sliderPosition(), 5);
    QCOMPARE(PageNumber(window)->text(), QString::fromUtf8("Pages 8–9 of 30"));
    press(Qt::Key_Backspace);  // none left: back where it was
    QCOMPARE(slider->sliderPosition(), 1);
    press(Qt::Key_2);
    press(Qt::Key_1);
    QCOMPARE(slider->sliderPosition(), 11);
    QCOMPARE(PageNumber(window)->text(), QString::fromUtf8("Pages 20–21 of 30"));
    press(Qt::Key_9);  // 219: past the pages, the last
    QCOMPARE(slider->sliderPosition(), 16);
    press(Qt::Key_Backspace);
    QCOMPARE(Preview(window)->GetPageIndex(), 0);  // the page shown stays

    press(Qt::Key_Return);  // the page typed, in the spread holding it
    QCOMPARE(Preview(window)->GetPageIndex(), 20);
    QCOMPARE(Preview(window)->GetSpreadPages(), (QList<int>{19, 20}));
    QCOMPARE(slider->value(), 11);
    QVERIFY(!thumbnails->isVisible());
    QCOMPARE(PageNumber(window)->text(), QString::fromUtf8("Pages 20–21 of 30"));
}

void TestMainWindow::doublePage_goToPage_pairedAgainMeanwhile_goesToThePageTyped()
{
    // Paired again while the keys operate the slider (the sizes read in the
    // background, here a blank page before page 2): its positions stay as
    // they were until Enter, which goes to the page typed.
    const QString album = Data(QStringLiteral("雙頁"));
    CreateUprightImages(
        album, {QStringLiteral("001.png"), QStringLiteral("002.png"), QStringLiteral("003.png"),
                QStringLiteral("004.png"), QStringLiteral("005.png")});  // 1 | 2 3 | 4 5
    settings_->SetDoublePage(true);
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    EnterPreviewIn(window, album, 1);
    QSlider* slider = Slider(window);
    QTest::keyClick(Preview(window), Qt::Key_G, Qt::ControlModifier);
    QTest::keyClick(slider, Qt::Key_5);
    QCOMPARE(slider->sliderPosition(), 3);
    Preview(window)->ToggleShift();  // 1 | _ 2 | 3 4 | 5
    QCOMPARE(Preview(window)->GetSpreads().size(), 4);
    QVERIFY(slider->hasFocus());  // still operated
    QCOMPARE(slider->maximum(), 3);
    QCOMPARE(slider->sliderPosition(), 3);
    QTest::keyClick(slider, Qt::Key_Return);
    QCOMPARE(Preview(window)->GetPageIndex(), 4);
    QCOMPARE(Preview(window)->GetSpreadPages(), QList<int>{4});
    QCOMPARE(slider->maximum(), 4);
    QCOMPARE(slider->value(), 4);
    QCOMPARE(PageNumber(window)->text(), QStringLiteral("Page 5 of 5"));
}

void TestMainWindow::doublePage_twoAnimations_statusBarShowsBothFramesAndPlaysBoth()
{
    // docs/milestones/M13-double-page.md, 雙頁時的動畫: the frames of both in
    // the order of the pages, the speed once; P plays and pauses both; what
    // is copied is the frame of the first page's.
    const QString album = Data(QStringLiteral("雙頁動畫"));
    CreateUprightImages(album, {QStringLiteral("001.png")});
    for (const QString& name : {QStringLiteral("002.gif"), QStringLiteral("003.gif")}) {
        QVERIFY(
            QFile::copy(TestImagePath(QStringLiteral("qt/animation.gif")), album + u'/' + name));
    }
    settings_->SetDoublePage(true);
    settings_->SetDoublePageWidePageSingle(false);  // the 64 x 48 animations side by side
    settings_->SetPreviewAnimationAutoplay(false);
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    EnterPreviewIn(window, album, 1);
    QCOMPARE(Preview(window)->GetAnimations().size(), 2);
    const auto* frame = window.findChild<QLabel*>(QStringLiteral("animationFrameLabel"));
    QVERIFY(frame->isVisible());
    QCOMPARE(frame->text(), QStringLiteral("1 / 5  1 / 5"));
    QTest::keyClick(Preview(window), Qt::Key_P);
    QVERIFY(Preview(window)->GetAnimation(0).IsPlaying());
    QVERIFY(Preview(window)->GetAnimation(1).IsPlaying());
    QTest::keyClick(Preview(window), Qt::Key_P);
    QVERIFY(!Preview(window)->IsAnimationPlaying());
    QTRY_VERIFY(Preview(window)->GetAnimation(0).GetReadyCount() > 1 &&
                Preview(window)->GetAnimation(1).GetReadyCount() > 1);
    const int first = Preview(window)->GetAnimation(0).GetFrameIndex();
    const int second = Preview(window)->GetAnimation(1).GetFrameIndex();
    Action(window, "actionAnimationSpeed7")->trigger();  // 2x
    QCOMPARE(frame->text(),
             QStringLiteral("%1 / 5  %2 / 5 (2\u00D7)").arg(first + 1).arg(second + 1));
    QTest::keyClick(Preview(window), Qt::Key_Period);
    QTRY_COMPARE(frame->text(), QStringLiteral("%1 / 5  %2 / 5 (2\u00D7)")
                                    .arg((first + 1) % 5 + 1)
                                    .arg((second + 1) % 5 + 1));
    QCOMPARE(window.GetFileActions().GetPreviewPage()->name, QStringLiteral("002.gif"));
    QCOMPARE(Preview(window)->GetAnimationFrameOf(window.GetFileActions().GetPreviewPage()->path),
             (first + 1) % 5);
}

void TestMainWindow::doublePage_settings_areAppliedAtOnce()
{
    // docs/milestones/M13-double-page.md, 圖 6: set in the settings dialog,
    // the double page, its rules and how two animations play apply at once.
    const QString album = Data(QStringLiteral("雙頁設定"));
    CreateUprightImages(
        album, {QStringLiteral("001.png"), QStringLiteral("002.png"), QStringLiteral("003.png")});
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    EnterPreviewIn(window, album, 0);
    QCOMPARE(Preview(window)->GetSpreadPages(), QList<int>{0});
    settings_->SetDoublePage(true);
    settings_->SetDoublePageFirstPageSingle(false);
    settings_->SetPreviewAnimationDoublePage(DoublePageAnimation::InOrder);
    window.ApplySettings();
    QVERIFY(Preview(window)->IsDoublePage());
    QVERIFY(Action(window, "action_preview_mode_toggle_double_page")->isChecked());
    QTRY_COMPARE(Preview(window)->GetSpreadPages(), (QList<int>{0, 1}));  // the cover paired
    QCOMPARE(Preview(window)->GetAnimationDoublePage(), DoublePageAnimation::InOrder);
    settings_->SetDoublePage(false);
    window.ApplySettings();
    QVERIFY(!Preview(window)->IsDoublePage());
    QCOMPARE(Preview(window)->GetSpreadPages(), QList<int>{0});
}

void TestMainWindow::doublePage_openedAtAPage_showsItsSpreadOnceListed()
{
    // Opened at a page (the command line, a file dropped): shown alone until
    // its folder is listed, then the spread holding it, both pages.
    const QString album = Data(QStringLiteral("雙頁動畫"));
    CreateUprightImages(album, {QStringLiteral("001.png")});
    for (const QString& name : {QStringLiteral("002.gif"), QStringLiteral("003.gif")}) {
        QVERIFY(
            QFile::copy(TestImagePath(QStringLiteral("qt/animation.gif")), album + u'/' + name));
    }
    settings_->SetDoublePage(true);
    settings_->SetDoublePageWidePageSingle(false);
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    window.show();
    window.OpenPaths({album + QStringLiteral("/002.gif")});
    QVERIFY(window.IsPreviewMode());
    QTRY_COMPARE(Preview(window)->GetSpreadPages(), (QList<int>{1, 2}));
    QTRY_COMPARE_WITH_TIMEOUT(Preview(window)->GetGeometry().GetSlotCount(), 2, 5000);
    QCOMPARE(Preview(window)->GetPage(1).path.GetName(), QStringLiteral("003.gif"));
    QCOMPARE(Preview(window)->GetAnimations().size(), 2);
}

void TestMainWindow::doublePage_keysCAndW_switchTheRulesAndSaveThem()
{
    // M13-02: C and W switch the cover alone and the wide pages alone, as
    // the settings dialog does: saved, and checked in the menu.
    const QString album = Data(QStringLiteral("雙頁規則"));
    CreateUprightImages(album, {QStringLiteral("001.png"), QStringLiteral("002.png"),
                                QStringLiteral("003.png"), QStringLiteral("004.png")});
    settings_->SetDoublePage(true);
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    EnterPreviewIn(window, album, 0);
    QCOMPARE(Preview(window)->GetSpreadPages(), QList<int>{0});
    QTest::keyClick(Preview(window), Qt::Key_C);
    QVERIFY(!settings_->GetDoublePageFirstPageSingle());
    QVERIFY(!Action(window, "action_preview_mode_toggle_first_page_single")->isChecked());
    QTRY_COMPARE(Preview(window)->GetSpreadPages(), (QList<int>{0, 1}));
    QTest::keyClick(Preview(window), Qt::Key_W);
    QVERIFY(!settings_->GetDoublePageWidePageSingle());
    QVERIFY(!Action(window, "action_preview_mode_toggle_wide_page_single")->isChecked());
    QTest::keyClick(Preview(window), Qt::Key_C);
    QVERIFY(settings_->GetDoublePageFirstPageSingle());
    QTRY_COMPARE(Preview(window)->GetSpreadPages(), QList<int>{0});
}

void TestMainWindow::readingMode_key3FromThumbnails_atTheCurrentImage()
{
    // docs/milestones/M14-reading-mode.md, 進入與離開: the current item when it
    // is an image, at the top of the view; the keys go to the pages.
    const QString album = Data(QStringLiteral("條漫"));
    CreateImages(album,
                 {QStringLiteral("001.png"), QStringLiteral("002.png"), QStringLiteral("003.png")});
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    EnterReadingIn(window, album, 1);
    ReadingPanel* reading = Reading(window);
    QVERIFY(reading->isVisible());
    QVERIFY(!IsShowingList(window));
    QCOMPARE(reading->GetCurrentPath().host, album + QStringLiteral("/002.png"));
    QCOMPARE(reading->GetScroll(), reading->GetLayout().GetPageTop(1));
    QVERIFY(QApplication::focusWidget() == reading);
    QVERIFY(Action(window, "action_global_toggle_reading_mode")->isChecked());
    QVERIFY(!Action(window, "action_global_toggle_preview_mode")->isChecked());
    QCOMPARE(window.findChild<QLineEdit*>(QStringLiteral("locationEdit"))->text(),
             QDir::toNativeSeparators(album + QStringLiteral("/002.png")));
    QVERIFY(Action(window, "action_global_go_back")->isEnabled());  // back to the thumbnails
    QVERIFY(!Action(window, "action_global_go_forward")->isEnabled());
}

void TestMainWindow::readingMode_key3WithoutImages_saysSo()
{
    MainWindow window(*settings_, paths_);
    NavigateAndWait(window, data_->path());  // only 作品A
    ShowWithFocusInList(window);
    QTest::keyClick(List(window), Qt::Key_3);
    QVERIFY(!window.IsReadingMode());
    QVERIFY(Action(window, "action_global_toggle_thumbnail_mode")->isChecked());
    QCOMPARE(Toasts(window), QStringList{QStringLiteral("There are no images in this folder")});
}

void TestMainWindow::readingMode_key1AndEscape_backToTheThumbnailsAtThePage()
{
    // With the page at the middle of the view selected.
    const QString album = Data(QStringLiteral("條漫"));
    CreateImages(album,
                 {QStringLiteral("001.png"), QStringLiteral("002.png"), QStringLiteral("003.png")});
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    EnterReadingIn(window, album, 0);
    ReadingPanel* reading = Reading(window);
    QTest::keyClick(reading, Qt::Key_Right);
    QTRY_COMPARE(reading->GetCurrentPage(), 1);
    QTest::keyClick(reading, Qt::Key_1);
    QVERIFY(!window.IsReadingMode());
    QVERIFY(IsShowingList(window));
    QCOMPARE(window.findChild<ThumbnailPanel*>()->GetCurrentNode()->name,
             QStringLiteral("002.png"));

    EnterReadingIn(window, album, 2);
    QTest::keyClick(reading, Qt::Key_Escape);
    QVERIFY(!window.IsReadingMode());
    QCOMPARE(window.findChild<ThumbnailPanel*>()->GetCurrentNode()->name,
             QStringLiteral("003.png"));
}

void TestMainWindow::readingMode_escapeInFullScreen_leavesFullScreenFirst()
{
    const QString album = Data(QStringLiteral("條漫"));
    CreateImages(album, {QStringLiteral("001.png"), QStringLiteral("002.png")});
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    EnterReadingIn(window, album, 0);
    QTest::keyClick(Reading(window), Qt::Key_F11);
    QTRY_VERIFY(window.isFullScreen());
    QTest::keyClick(Reading(window), Qt::Key_Escape);
    QTRY_VERIFY(!window.isFullScreen());
    QVERIFY(window.IsReadingMode());
    QTest::keyClick(Reading(window), Qt::Key_Escape);
    QVERIFY(!window.IsReadingMode());
}

void TestMainWindow::readingMode_key3FromThePreview_staysOnThePageAndKey2GoesBack()
{
    // From the preview mode, its page; back with 1, the page at the middle
    // of the view.
    const QString album = Data(QStringLiteral("條漫"));
    CreateImages(album,
                 {QStringLiteral("001.png"), QStringLiteral("002.png"), QStringLiteral("003.png")});
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    EnterPreviewIn(window, album, 1);
    QTest::keyClick(Preview(window), Qt::Key_3);
    QVERIFY(window.IsReadingMode());
    ReadingPanel* reading = Reading(window);
    QTRY_COMPARE(reading->GetCurrentPage(), 1);
    QVERIFY(Preview(window)->GetPagePath().host.isEmpty());  // the preview mode left
    QTest::keyClick(reading, Qt::Key_Right);
    QTRY_COMPARE(reading->GetCurrentPage(), 2);
    QTest::keyClick(reading, Qt::Key_2);
    QVERIFY(window.IsPreviewMode());
    QCOMPARE(Preview(window)->GetPagePath().host, album + QStringLiteral("/003.png"));
    QVERIFY(QApplication::focusWidget() == Preview(window));
    QVERIFY(!reading->IsLoading());  // the reading mode left
}

void TestMainWindow::readingMode_pagesShorterThanHalfTheView_backOnThePageEntered()
{
    // Pages shorter than half the view (wide, 400 x 50): entered on one, it
    // is the current page, though the line at the middle of the view is on a
    // later one; back in the preview mode, on it (code review).
    const QString album = Data(QStringLiteral("橫幅"));
    QVERIFY(QDir().mkpath(album));
    QImage banner(400, 50, QImage::Format_RGB32);
    banner.fill(Qt::darkYellow);
    for (int i = 1; i <= 8; ++i) {
        QVERIFY(
            banner.save(album + QStringLiteral("/%1.png").arg(i, 3, 10, QLatin1Char('0')), "PNG"));
    }
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    EnterPreviewIn(window, album, 2);
    QTest::keyClick(Preview(window), Qt::Key_3);
    QVERIFY(window.IsReadingMode());
    ReadingPanel* reading = Reading(window);
    QTRY_VERIFY(!window.IsLoading() && reading->GetCurrentPage() >= 0);
    QCOMPARE(reading->GetCurrentPage(), 2);
    QVERIFY(reading->GetLayout().GetCurrentPage(reading->GetScroll()) > 2);
    QCOMPARE(PageNumber(window)->text(), QStringLiteral("Page 3 of 8"));
    QTest::keyClick(reading, Qt::Key_2);
    QVERIFY(window.IsPreviewMode());
    QCOMPARE(Preview(window)->GetPagePath().host, album + QStringLiteral("/003.png"));
}

void TestMainWindow::readingMode_statusBarAndSlider_followThePageAtTheMiddle()
{
    // 圖 1: the page number, the name, the page width where the zoom is;
    // the page slider a position for each page.
    const QString album = Data(QStringLiteral("條漫"));
    CreateImages(album,
                 {QStringLiteral("001.png"), QStringLiteral("002.png"), QStringLiteral("003.png")});
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    EnterReadingIn(window, album, 0);
    auto* name = window.findChild<QLabel*>(QStringLiteral("pageNameLabel"));
    auto* zoom = window.findChild<QLabel*>(QStringLiteral("zoomLabel"));
    QVERIFY(IsBottomBarShown(window));
    QVERIFY(PageNumber(window)->isVisible());
    QVERIFY(!window.findChild<QLabel*>(QStringLiteral("itemCountLabel"))->isVisible());
    QCOMPARE(PageNumber(window)->text(), QStringLiteral("Page 1 of 3"));
    QCOMPARE(name->text(), QStringLiteral("001.png"));
    QCOMPARE(zoom->text(), QStringLiteral("Width 100%"));
    QSlider* slider = Slider(window);
    QCOMPARE(slider->minimum(), 1);
    QCOMPARE(slider->maximum(), 3);
    QCOMPARE(slider->value(), 1);
    QVERIFY(slider->isEnabled());

    QTest::keyClick(Reading(window), Qt::Key_Right);
    QTRY_COMPARE(PageNumber(window)->text(), QStringLiteral("Page 2 of 3"));
    QCOMPARE(name->text(), QStringLiteral("002.png"));
    QCOMPARE(slider->value(), 2);
    QTest::keyClick(Reading(window), Qt::Key_Minus, Qt::ControlModifier);
    QCOMPARE(zoom->text(), QStringLiteral("Width 90%"));
}

void TestMainWindow::readingMode_pageSliderLetGo_goesToThatPage()
{
    const QString album = Data(QStringLiteral("條漫"));
    CreateImages(album,
                 {QStringLiteral("001.png"), QStringLiteral("002.png"), QStringLiteral("003.png")});
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    EnterReadingIn(window, album, 0);
    ReadingPanel* reading = Reading(window);
    QSlider* slider = Slider(window);
    slider->setSliderDown(true);
    slider->setSliderPosition(3);
    QCOMPARE(PageNumber(window)->text(), QStringLiteral("Page 3 of 3"));
    QCOMPARE(reading->GetCurrentPage(), 0);  // not while it is dragged
    slider->setSliderDown(false);
    QCOMPARE(reading->GetCurrentPage(), 2);
    QCOMPARE(reading->GetScroll(),
             reading->GetLayout().ClampScroll(reading->GetLayout().GetPageTop(2)));
    QCOMPARE(slider->value(), 3);
}

void TestMainWindow::readingMode_widthChanged_isSaved()
{
    // The page width chosen there is the setting (待確認問題 13).
    const QString album = Data(QStringLiteral("條漫"));
    CreateImages(album, {QStringLiteral("001.png"), QStringLiteral("002.png")});
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    EnterReadingIn(window, album, 0);
    QTest::keyClick(Reading(window), Qt::Key_Minus, Qt::ControlModifier);
    QTest::keyClick(Reading(window), Qt::Key_Minus, Qt::ControlModifier);
    QCOMPARE(Reading(window)->GetWidthPercent(), 80);
    QCOMPARE(settings_->GetReadingWidthPercent(), 80);
    QTRY_COMPARE(SavedSettings()->GetReadingWidthPercent(), 80);
}

void TestMainWindow::readingMode_openImagesSet_imagesOpenInIt()
{
    // viewer.reading_mode.open_images (待確認問題 1, 14): Enter in the
    // thumbnails, and a path given.
    const QString album = Data(QStringLiteral("條漫"));
    CreateImages(album, {QStringLiteral("001.png"), QStringLiteral("002.png")});
    settings_->SetOpenImageMode(ViewMode::Reading);
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    NavigateAndWait(window, album);
    ShowWithFocusInList(window);
    List(window)->setCurrentIndex(List(window)->model()->index(1, 0));
    QTest::keyClick(List(window), Qt::Key_Return);
    QVERIFY(window.IsReadingMode());
    QTRY_COMPARE(Reading(window)->GetCurrentPage(), 1);

    QTest::keyClick(Reading(window), Qt::Key_1);
    NavigateAndWait(window, data_->path());
    window.OpenPaths({album + QStringLiteral("/001.png")});
    QVERIFY(window.IsReadingMode());
    QTRY_COMPARE(Reading(window)->GetCurrentPath().host, album + QStringLiteral("/001.png"));
}

void TestMainWindow::readingMode_history_recordsTheModeAndOpensInIt()
{
    // The page at the middle of the view, read in the reading mode: opened
    // from the history in it (待確認問題 7).
    const QString album = Data(QStringLiteral("條漫"));
    CreateImages(album,
                 {QStringLiteral("001.png"), QStringLiteral("002.png"), QStringLiteral("003.png")});
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    EnterReadingIn(window, album, 1);
    // Recorded once seen a while (M30-08).
    QTRY_COMPARE(window.GetReadingHistory().GetEntries().size(), 1);
    const ReadingHistory::Entry& entry = window.GetReadingHistory().GetEntries().first();
    QCOMPARE(entry.location.host, album);
    QCOMPARE(entry.page_name, QStringLiteral("002.png"));
    QCOMPARE(entry.page_index, 1);
    QCOMPARE(entry.mode, ReadingHistory::Mode::Reading);

    QTest::keyClick(Reading(window), Qt::Key_1);
    NavigateAndWait(window, data_->path());
    TriggerHistoryItem(window, 0);
    QTRY_VERIFY(window.IsReadingMode());
    QTRY_COMPARE(Reading(window)->GetCurrentPage(), 1);
}

void TestMainWindow::readingMode_settings_areApplied()
{
    // docs/milestones/M14-reading-mode.md, 設定: the reading mode's, and the
    // interpolation shared with the preview mode.
    MainWindow window(*settings_, paths_);
    ReadingPanel* reading = Reading(window);
    QVERIFY(reading->GetSmoothScrolling());
    QCOMPARE(reading->GetInterpolation(), settings_->GetPreviewInterpolation());
    settings_->SetReadingWidthPercent(70);
    settings_->SetReadingPageGap(10);
    settings_->SetReadingSmoothScrolling(false);
    settings_->SetPreviewInterpolation(Interpolation::Lanczos);
    window.ApplySettings();
    QCOMPARE(reading->GetWidthPercent(), 70);
    QCOMPARE(reading->GetLayout().GetOptions().gap,
             qRound(10 * reading->viewport()->devicePixelRatioF()));
    QVERIFY(!reading->GetSmoothScrolling());
    QCOMPARE(reading->GetInterpolation(), Interpolation::Lanczos);
}

void TestMainWindow::readingMode_widthChangedInTheSettings_statusBarAndToolBarShowIt()
{
    // Changed in the settings dialog (or restored to its default) while the
    // pages are read: the status bar and the tool bar show it too (code
    // review).
    const QString album = Data(QStringLiteral("條漫"));
    CreateImages(album, {QStringLiteral("001.png"), QStringLiteral("002.png")});
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    EnterReadingIn(window, album, 0);
    settings_->SetReadingWidthPercent(70);
    window.ApplySettings();
    QCOMPARE(Reading(window)->GetWidthPercent(), 70);
    QCOMPARE(window.findChild<QLabel*>(QStringLiteral("zoomLabel"))->text(),
             QStringLiteral("Width 70%"));
    QCOMPARE(window.findChild<QToolButton*>(QStringLiteral("pageWidthButton"))->text(),
             QStringLiteral("70%"));
}

void TestMainWindow::readingMode_originalSize_shownAndSaved()
{
    // M14-01: M switches to the original size and back; the status bar and
    // the tool bar say it, and it is the setting from then on.
    const QString album = Data(QStringLiteral("條漫"));
    CreateImages(album, {QStringLiteral("001.png"), QStringLiteral("002.png")});
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    EnterReadingIn(window, album, 0);
    auto* zoom = window.findChild<QLabel*>(QStringLiteral("zoomLabel"));
    auto* button = window.findChild<QToolButton*>(QStringLiteral("pageWidthButton"));
    QTest::keyClick(Reading(window), Qt::Key_M);
    QVERIFY(Reading(window)->IsOriginalSize());
    QCOMPARE(zoom->text(), QStringLiteral("Original Size"));
    QCOMPARE(button->text(), QStringLiteral("Original Size"));
    QVERIFY(settings_->GetReadingOriginalSize());
    QTest::keyClick(Reading(window), Qt::Key_M);
    QVERIFY(!Reading(window)->IsOriginalSize());
    QCOMPARE(zoom->text(), QStringLiteral("Width 100%"));
    QCOMPARE(button->text(), QStringLiteral("100%"));
    QVERIFY(!settings_->GetReadingOriginalSize());
    // From the settings (the Reading tab).
    settings_->SetReadingOriginalSize(true);
    window.ApplySettings();
    QVERIFY(Reading(window)->IsOriginalSize());
    QCOMPARE(zoom->text(), QStringLiteral("Original Size"));
}

void TestMainWindow::zoomInput_readingModeOriginalSize_startsFromTheWidthShown()
{
    // In the original size, the width typed starts from the percent the page
    // is shown at, not the percent kept for later (M14-01, code review).
    const QString album = Data(QStringLiteral("大圖"));
    QVERIFY(QDir().mkpath(album));
    QImage page(1600, 1200, QImage::Format_RGB32);
    page.fill(Qt::darkGreen);
    QVERIFY(page.save(album + QStringLiteral("/001.png")));
    settings_->SetReadingWidthPercent(65);
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    EnterReadingIn(window, album, 0);
    QTest::keyClick(Reading(window), Qt::Key_M);
    QVERIFY(Reading(window)->IsOriginalSize());
    const int shown = Reading(window)->GetShownWidthPercent();
    QVERIFY(shown > 100);  // 1600 wide, in a window 800 wide
    QTest::mouseClick(window.findChild<QLabel*>(QStringLiteral("zoomLabel")), Qt::LeftButton);
    QCOMPARE(window.findChild<QLineEdit*>(QStringLiteral("zoomInput"))->text(),
             QString::number(shown));
}

void TestMainWindow::readingMode_failedPageSeenInBothModes_isReportedOnce()
{
    // Seen in the preview mode, then in the reading mode: one row of the
    // error list for the page (M14, implementation decision 5).
    const QString album = Data(QStringLiteral("條漫"));
    CreateImages(album, {QStringLiteral("001.png")});
    CreateFile(album + QStringLiteral("/002.png"));  // not an image
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    const auto page_errors = [&window, &album] {
        int count = 0;
        for (const LoadError& error : window.GetErrorCenter().GetErrors()) {
            if (error.path.host == album + QStringLiteral("/002.png")) {
                ++count;
            }
        }
        return count;
    };
    NavigateAndWait(window, album);
    ShowWithFocusInList(window);
    QTRY_COMPARE(page_errors(), 1);  // its thumbnail
    EnterPreviewIn(window, album, 1);
    QTRY_COMPARE(page_errors(), 2);  // the page, in the preview mode
    QSignalSpy failed(Reading(window), &ReadingPanel::PageFailed);
    QTest::keyClick(Preview(window), Qt::Key_3);
    QVERIFY(window.IsReadingMode());
    QTRY_COMPARE(failed.count(), 1);  // to the window
    QCoreApplication::processEvents();
    QCOMPARE(page_errors(), 2);  // not again
}

void TestMainWindow::readingMode_menus_showItsItemsOnly()
{
    // docs/milestones/M14-reading-mode.md, 圖 4.
    const QString album = Data(QStringLiteral("條漫"));
    CreateImages(album, {QStringLiteral("001.png"), QStringLiteral("002.png")});
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    EnterReadingIn(window, album, 0);
    QCOMPARE(DisplayedItems(Menu(window, "menuFile")),
             (QStringList{"action_global_open_file", "action_global_open_folder", "|",
                          "action_global_show_in_explorer", "|", "action_global_move_to_trash", "|",
                          "action_global_show_image_info", "|", "action_global_settings", "|",
                          "action_global_quit"}));
    QCOMPARE(
        DisplayedItems(Menu(window, "menuEdit")),
        (QStringList{"action_global_undo", "action_global_redo", "|", "action_global_copy_image"}));
    // In the preview mode's groups since M32.5 (docs/milestones/
    // M32.5-interface-structure.md, 工作項目 3): the page width second.
    QCOMPARE(DisplayedItems(Menu(window, "menuView")),
             (QStringList{"action_global_toggle_thumbnail_mode",
                          "action_global_toggle_preview_mode",
                          "action_global_toggle_reading_mode",
                          "|",
                          "menuPageWidth",
                          "|",
                          "menuReadingAnimation",  // M16.5
                          "menuInterpolation",
                          "|",
                          "menuLayout",
                          "action_reading_mode_toggle_control_bars",
                          "action_global_toggle_folder_tree",
                          "action_global_toggle_bookmarks_bar",
                          "action_global_toggle_fullscreen",
                          "action_global_toggle_immersive_mode",
                          "|",
                          "menuSort",
                          "|",
                          "action_global_show_error_list",
                          "action_global_refresh"}));
    QCOMPARE(ShownItems(Menu(window, "menuPageWidth")),  // wider ones first (M14-01)
             (QStringList{"action_reading_mode_zoom_original", "actionPageWidth200",
                          "actionPageWidth150", "action_reading_mode_zoom_fit", "actionPageWidth90",
                          "actionPageWidth80", "actionPageWidth70", "actionPageWidth60",
                          "actionPageWidth50", "actionShrinkOnly", "action_reading_mode_zoom_in",
                          "action_reading_mode_zoom_out", "action_reading_mode_input_zoom"}));
    // The pages in the preview mode's order since M32.5 (工作項目 3): the
    // first and the last after the next and the previous.
    QCOMPARE(
        DisplayedItems(Menu(window, "menuGo")),
        (QStringList{"action_global_go_back", "action_global_go_forward", "action_global_go_up",
                     "actionBackToThumbnails", "|", "action_reading_mode_next_image",
                     "action_reading_mode_previous_image", "action_reading_mode_scroll_to_top",
                     "action_reading_mode_scroll_to_bottom", "action_reading_mode_go_to_page", "|",
                     "action_reading_mode_next_folder", "action_reading_mode_previous_folder"}));
    // The interpolation chosen there is the preview mode's too.
    Action(window, "actionInterpolation4")->trigger();  // Lanczos
    QCOMPARE(Reading(window)->GetInterpolation(), Interpolation::Lanczos);
    QCOMPARE(settings_->GetPreviewInterpolation(), Interpolation::Lanczos);
}

void TestMainWindow::readingMode_toolBar_hasThePageWidth()
{
    // 圖 1: the page width's menu showing it, zoom out and in (the page
    // width), full screen.
    const QString album = Data(QStringLiteral("條漫"));
    CreateImages(album, {QStringLiteral("001.png"), QStringLiteral("002.png")});
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    EnterReadingIn(window, album, 0);
    // The modes' buttons at the end since M32.5 (實作時的決定 2, M32.5-01).
    QCOMPARE(
        ShownToolBarItems(window),
        (QStringList{"action_global_go_back", "action_global_go_forward", "action_global_go_up",
                     "action_global_refresh", "locationEdit", "pageWidthButton", "actionZoomOut",
                     "actionZoomIn", "action_global_toggle_fullscreen",
                     "action_global_toggle_thumbnail_mode", "action_global_toggle_preview_mode",
                     "action_global_toggle_reading_mode"}));
    auto* button = window.findChild<QToolButton*>(QStringLiteral("pageWidthButton"));
    QCOMPARE(button->text(), QStringLiteral("100%"));
    QCOMPARE(button->focusPolicy(), Qt::NoFocus);  // the keys stay with the pages
    QAction* eighty = nullptr;
    for (QAction* action : button->menu()->actions()) {
        if (action->objectName() == QStringLiteral("actionPageWidth80")) {
            eighty = action;
        }
    }
    QVERIFY(eighty != nullptr);
    eighty->trigger();
    QCOMPARE(Reading(window)->GetWidthPercent(), 80);
    QCOMPARE(button->text(), QStringLiteral("80%"));
    QCOMPARE(settings_->GetReadingWidthPercent(), 80);
    Action(window, "actionZoomIn")->trigger();
    QCOMPARE(Reading(window)->GetWidthPercent(), 90);
    QCOMPARE(button->text(), QStringLiteral("90%"));
    Action(window, "actionZoomOut")->trigger();
    QCOMPARE(Reading(window)->GetWidthPercent(), 80);
    QTest::keyClick(Reading(window), Qt::Key_1);  // the thumbnails, then the preview mode
    EnterPreviewIn(window, album, 0);
    QVERIFY(!ShownToolBarItems(window).contains(QStringLiteral("pageWidthButton")));
}

void TestMainWindow::readingMode_contextMenu_onThePageClicked()
{
    // 圖 4: the file operations and the image information on the page
    // clicked while it is open; the keys' on the page at the middle of the
    // view. The image information stays on the page clicked until the page
    // at the middle is another.
    const QString album = Data(QStringLiteral("條漫"));
    CreateImages(album,
                 {QStringLiteral("001.png"), QStringLiteral("002.png"), QStringLiteral("003.png")});
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    EnterReadingIn(window, album, 0);
    ReadingPanel* reading = Reading(window);
    reading->SetScroll(300);  // the bottom of 001.png, the top of 002.png below it
    QCOMPARE(reading->GetCurrentPage(), 0);
    QCOMPARE(window.GetFileActions().GetPreviewPage()->name, QStringLiteral("001.png"));
    QWidget* view = reading->viewport();
    const QPoint below = view->mapToGlobal(QPoint(view->width() / 2, view->height() - 20));
    QAction* image_info = Action(window, "action_global_show_image_info");
    const auto name_shown = [&window](const QString& name) {
        auto* dialog = window.findChild<ImageInfoDialog*>();
        return dialog != nullptr && !dialog->IsLoading() &&
               dialog->GetText().startsWith(QStringLiteral("Name: %1\n").arg(name));
    };
    {
        const std::unique_ptr<QMenu> menu(window.CreateReadingContextMenu(below));
        QCOMPARE(
            ShownItems(menu.get()),
            (QStringList{"action_reading_mode_next_folder", "action_reading_mode_previous_folder",
                         "menuPageWidth", "action_global_toggle_fullscreen", "actionToPreviewMode",
                         "actionBackToThumbnails", "action_global_add_bookmark",
                         "action_global_show_in_explorer", "action_global_copy_image",
                         "action_global_show_image_info", "action_global_move_to_trash"}));
        QCOMPARE(window.GetFileActions().GetPreviewPage()->name, QStringLiteral("002.png"));
        image_info->trigger();
    }
    QCOMPARE(window.GetFileActions().GetPreviewPage()->name, QStringLiteral("001.png"));
    QTRY_VERIFY(name_shown(QStringLiteral("002.png")));
    reading->SetScroll(320);  // the same page at the middle
    QVERIFY(name_shown(QStringLiteral("002.png")));
    reading->GoToPage(2);
    QTRY_VERIFY(name_shown(QStringLiteral("003.png")));

    // Beside the column (narrower than the view), the page at the middle.
    reading->SetWidthPercent(50);
    const QPoint beside = view->mapToGlobal(QPoint(10, view->height() / 2));
    {
        const std::unique_ptr<QMenu> menu(window.CreateReadingContextMenu(beside));
        QCOMPARE(window.GetFileActions().GetPreviewPage()->name, QStringLiteral("003.png"));
    }
    // Its preview mode: the page at the middle.
    {
        const std::unique_ptr<QMenu> menu(window.CreateReadingContextMenu(below));
        Action(window, "actionToPreviewMode")->trigger();
    }
    QVERIFY(window.IsPreviewMode());
    QCOMPARE(Preview(window)->GetPagePath().GetName(), QStringLiteral("003.png"));
}

void TestMainWindow::readingMode_contextMenu_newItemsInTheOrderOfFigure7()
{
    // docs/milestones/M27-display-and-switching.md, 圖 7 (設計重點 10.2,
    // 10.3): the Go menu's folders at the top, with their keys; the View
    // menu's page width (as the toolbar's 「100% ▼」) before the preview mode;
    // the Bookmarks menu's first of the file's.
    const QString album = Data(QStringLiteral("條漫"));
    CreateImages(album, {QStringLiteral("001.png"), QStringLiteral("002.png")});
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    EnterReadingIn(window, album, 0);
    const std::unique_ptr<QMenu> menu(window.CreateReadingContextMenu(std::nullopt));
    // As the preview mode's since M32.5 (docs/milestones/
    // M32.5-interface-structure.md, 工作項目 3): the modes a group of their own.
    QCOMPARE(
        DisplayedItems(menu.get()),
        (QStringList{"action_reading_mode_next_folder", "action_reading_mode_previous_folder", "|",
                     "menuPageWidth", "action_global_toggle_fullscreen", "|", "actionToPreviewMode",
                     "actionBackToThumbnails", "|", "action_global_add_bookmark",
                     "action_global_show_in_explorer", "action_global_copy_image",
                     "action_global_show_image_info", "|", "action_global_move_to_trash"}));
    QVERIFY(menu->actions().contains(Menu(window, "menuPageWidth")->menuAction()));
    QVERIFY(Menu(window, "menuGo")
                ->actions()
                .contains(Action(window, "action_reading_mode_next_folder")));
    QCOMPARE(Action(window, "action_reading_mode_next_folder")->shortcut(),
             QKeySequence(Qt::ALT | Qt::Key_Down));
    QCOMPARE(Action(window, "action_reading_mode_previous_folder")->shortcut(),
             QKeySequence(Qt::ALT | Qt::Key_Up));
}

void TestMainWindow::readingMode_contextMenu_newItemsDoWhatTheMenusDo()
{
    // 設計重點 10.3: chosen in the menu, each does what the menus' does: the
    // page width, bookmarking the location, the folders beside (the mode
    // staying).
    const QString series = Data(QStringLiteral("系列"));
    const QString first = series + QStringLiteral("/第1卷");
    const QString second = series + QStringLiteral("/第2卷");
    CreateImages(first, {QStringLiteral("001.png"), QStringLiteral("002.png")});
    CreateImages(second, {QStringLiteral("001.png"), QStringLiteral("002.png")});
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    EnterReadingIn(window, first, 0);
    // A menu of its own each time, as for each right click.
    const auto choose = [&window](const char* name) {
        const std::unique_ptr<QMenu> menu(window.CreateReadingContextMenu(std::nullopt));
        QAction* item = ItemOf(menu.get(), QLatin1String(name));
        QVERIFY2(item != nullptr && item->isEnabled(), name);
        item->trigger();
    };
    choose("actionPageWidth50");
    QCOMPARE(Reading(window)->GetWidthPercent(), 50);

    choose("action_global_add_bookmark");
    QCOMPARE(CloseBookmarkBubble(window), QStringLiteral("Bookmark Added"));
    const BookmarkStore& bookmarks = window.GetBookmarks();
    QCOMPARE(bookmarks.GetBar().children.size(), qsizetype(1));
    const BookmarkStore::Item& bookmark = bookmarks.GetBar().children.at(0);
    QCOMPARE(bookmark.location, (VfsPath{first, QString()}));
    QVERIFY(bookmark.page.has_value());
    QCOMPARE(bookmark.page->name, QStringLiteral("001.png"));
    QCOMPARE(bookmark.page->mode, BookmarkStore::Mode::Reading);

    QSignalSpy ready(&window.GetNavigator(), &ContentNavigator::ItemsReady);
    choose("action_reading_mode_next_folder");
    QVERIFY(ready.wait());
    QCOMPARE(window.GetNavigator().GetLocation().host, second);
    QVERIFY(window.IsReadingMode());
    choose("action_reading_mode_previous_folder");
    QVERIFY(ready.wait());
    QCOMPARE(window.GetNavigator().GetLocation().host, first);
    QVERIFY(window.IsReadingMode());
}

void TestMainWindow::readingMode_contextMenuWhilePagesListedAgain_imageInfoOfThePageClicked()
{
    // As in the preview mode (M23): a page listed before the others while
    // the menu over 002.png is open.
    const QString album = Data(QStringLiteral("條漫"));
    CreateImages(album,
                 {QStringLiteral("001.png"), QStringLiteral("002.png"), QStringLiteral("003.png")});
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    EnterReadingIn(window, album, 0);
    ReadingPanel* reading = Reading(window);
    reading->SetScroll(300);  // the bottom of 001.png, the top of 002.png below it
    QWidget* view = reading->viewport();
    const QPoint below = view->mapToGlobal(QPoint(view->width() / 2, view->height() - 20));
    QAction* image_info = Action(window, "action_global_show_image_info");
    {
        const std::unique_ptr<QMenu> menu(window.CreateReadingContextMenu(below));
        QCOMPARE(window.GetFileActions().GetPreviewPage()->name, QStringLiteral("002.png"));
        CreateImages(album, {QStringLiteral("000.png")});
        QSignalSpy ready(&window.GetNavigator(), &ContentNavigator::ItemsReady);
        Action(window, "action_global_refresh")->trigger();
        QVERIFY(ready.wait());
        QCOMPARE(reading->GetPageCount(), 4);
        image_info->trigger();
    }
    QTRY_VERIFY(IsImageInfoOf(window, QStringLiteral("002.png")));
}

void TestMainWindow::readingMode_controlBars_autoHiddenByTheViewLayout()
{
    // docs/milestones/M14-reading-mode.md, 控制列與全螢幕: Tab shows and
    // hides them. The layout's, the preview mode's too
    // (docs/milestones/M28-layout.md, 設計重點 1; the reading mode's own
    // settings before); the thumbnails' shown always (M28-01).
    settings_->SetBarMode(LayoutBar::Top, BarMode::AutoHide);
    settings_->SetBarMode(LayoutBar::Bottom, BarMode::AutoHide);
    const QString album = Data(QStringLiteral("條漫"));
    CreateImages(album, {QStringLiteral("001.png"), QStringLiteral("002.png")});
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    EnterReadingIn(window, album, 0);
    QVERIFY(!ToolBar(window)->isVisible());
    QVERIFY(!IsBottomBarShown(window));
    QTest::keyClick(Reading(window), Qt::Key_Tab);
    QVERIFY(IsTopBarShown(window));
    QVERIFY(IsBottomBarShown(window));
    QTest::keyClick(Reading(window), Qt::Key_Tab);
    QVERIFY(!ToolBar(window)->isVisible());
    QVERIFY(QApplication::focusWidget() == Reading(window));
    QTest::keyClick(Reading(window), Qt::Key_2);  // the preview mode: the same layout
    QVERIFY(window.IsPreviewMode());
    QVERIFY(!ToolBar(window)->isVisible());
    QVERIFY(!IsBottomBarShown(window));
    QTest::keyClick(Preview(window), Qt::Key_1);  // the thumbnails: browsing's, shown
    QVERIFY(!window.IsPreviewMode());
    QVERIFY(IsTopBarShown(window));
    QVERIFY(window.statusBar()->isVisible());  // the bottom bar there: no page slider
}

void TestMainWindow::readingMode_controlBars_floatOverThePagesWithoutMovingThem()
{
    // As in the preview mode (圖 3 of M7): shown over the pages, which keep
    // their place, and the column its size.
    settings_->SetBarMode(LayoutBar::Top, BarMode::AutoHide);
    settings_->SetBarMode(LayoutBar::Bottom, BarMode::AutoHide);
    const QString album = Data(QStringLiteral("大圖"));
    QVERIFY(QDir().mkpath(album));
    CreateStripedImage(album + QStringLiteral("/001.png"));
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    EnterReadingIn(window, album, 0);
    ReadingPanel* reading = Reading(window);
    QTRY_VERIFY(reading->GetLoadedPage(0) != nullptr);
    const int width = reading->GetLayout().GetColumnWidth();
    const qint64 scroll = reading->GetScroll();
    // A column through the middle of the page, away from the bars.
    const auto column = [&window] {
        const QImage grab = window.grab().toImage();
        QList<QRgb> colours;
        for (int y = 150; y < 450; y += 5) {
            colours << grab.pixel((QPointF(400, y) * grab.devicePixelRatio()).toPoint());
        }
        return colours;
    };
    const QList<QRgb> before = column();
    QWidget* view = reading->viewport();

    QTest::mouseMove(view, QPoint(400, 2));
    QTRY_VERIFY(IsTopBarShown(window));
    QCOMPARE(reading->GetLayout().GetColumnWidth(), width);
    QCOMPARE(reading->GetScroll(), scroll);
    QCOMPARE(column(), before);
    QTest::mouseMove(view, QPoint(400, 300));
    QTRY_VERIFY(!ToolBar(window)->isVisible());
    QCOMPARE(column(), before);

    QTest::mouseMove(view, QPoint(400, view->height() - 2));
    QTRY_VERIFY(IsBottomBarShown(window));
    QCOMPARE(reading->GetScroll(), scroll);
    QCOMPARE(column(), before);
    QTest::mouseMove(view, QPoint(400, 300));
    QTRY_VERIFY(!window.statusBar()->isVisible());
    QCOMPARE(column(), before);
}

void TestMainWindow::readingMode_scrollBarUnderTheMouse_noControlBarCalledOut()
{
    // docs/milestones/M30-startup-history.md, M30-06: the mouse on the
    // scroll bar drawn over the pages (to drag it), at the top bar's place:
    // the auto-hidden top bar not called out over it; away from the bar,
    // called out as ever.
    settings_->SetBarMode(LayoutBar::Top, BarMode::AutoHide);
    const QString album = Data(QStringLiteral("大圖"));
    QVERIFY(QDir().mkpath(album));
    CreateStripedImage(album + QStringLiteral("/001.png"));
    CreateStripedImage(album + QStringLiteral("/002.png"));
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    EnterReadingIn(window, album, 0);
    ReadingPanel* reading = Reading(window);
    QTRY_VERIFY(reading->GetLoadedPage(0) != nullptr);
    auto* bar = reading->findChild<OverlayScrollBar*>(QStringLiteral("overlayVerticalScrollBar"));
    QVERIFY(bar != nullptr);
    QTRY_VERIFY(bar->isVisible());
    QWidget* view = reading->viewport();
    MoveMouseTo(view, QPoint(400, 300));
    MoveMouseTo(view, QPoint(view->width() - 3, 2));
    QVERIFY(bar->IsWide());
    QVERIFY(!window.IsAboutToFloat(LayoutBar::Top));
    QVERIFY(!IsTopBarShown(window));
    MoveMouseTo(view, QPoint(400, 2));
    QTRY_VERIFY(IsTopBarShown(window));
}

void TestMainWindow::zoomInput_previewMode_theScaleTypedIsTheCustomScale()
{
    // docs/milestones/M14-reading-mode.md, 圖 6 (待確認問題 15): a click on
    // the zoom in the status bar types it in, all selected; Enter shows the
    // page at it, in the custom scale (saved). The range and the keys show
    // where the name is.
    const QString album = Data(QStringLiteral("畫冊"));
    CreateImages(album, {QStringLiteral("001.png"), QStringLiteral("002.png")});
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    EnterPreviewIn(window, album, 0);
    auto* zoom = window.findChild<QLabel*>(QStringLiteral("zoomLabel"));
    auto* input = window.findChild<QLineEdit*>(QStringLiteral("zoomInput"));
    auto* name = window.findChild<ElidedLabel*>(QStringLiteral("pageNameLabel"));
    QVERIFY(!input->isVisible());
    const int scale = qRound(Preview(window)->GetGeometry().GetScale() * 100);
    QTest::mouseClick(zoom, Qt::LeftButton);
    QVERIFY(input->isVisible());
    QVERIFY(!zoom->isVisible());
    QCOMPARE(input->text(), QString::number(scale));
    QCOMPARE(input->selectedText(), input->text());
    QVERIFY(input->hasFocus());
    QCOMPARE(name->GetFullText(), QStringLiteral("Scale (10–800): Enter to apply, Esc to cancel"));
    QTest::keyClicks(input, QStringLiteral("150"));
    QTest::keyClick(input, Qt::Key_Return);
    QVERIFY(!input->isVisible());
    QVERIFY(zoom->isVisible());
    QCOMPARE(Preview(window)->GetDisplayMode(), DisplayMode::CustomScale);
    QCOMPARE(Preview(window)->GetCustomScale(), 150);
    QCOMPARE(zoom->text(), QStringLiteral("150%"));
    QCOMPARE(name->GetFullText(), QStringLiteral("001.png"));
    QVERIFY(QApplication::focusWidget() == Preview(window));
    QCOMPARE(settings_->GetPreviewCustomScale(), 150);
    QCOMPARE(settings_->GetPreviewDisplayMode(), DisplayMode::CustomScale);
}

void TestMainWindow::zoomInput_readingMode_theWidthTypedIsThePageWidth()
{
    // The same place shows the page width there: typed, the width; out of
    // its range, the nearest; Esc changes nothing.
    const QString album = Data(QStringLiteral("條漫"));
    CreateImages(album, {QStringLiteral("001.png"), QStringLiteral("002.png")});
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    EnterReadingIn(window, album, 0);
    auto* zoom = window.findChild<QLabel*>(QStringLiteral("zoomLabel"));
    auto* input = window.findChild<QLineEdit*>(QStringLiteral("zoomInput"));
    auto* name = window.findChild<ElidedLabel*>(QStringLiteral("pageNameLabel"));
    QTest::mouseClick(zoom, Qt::LeftButton);
    QCOMPARE(input->text(), QStringLiteral("100"));
    QCOMPARE(name->GetFullText(),
             QStringLiteral("Page width (20–400): Enter to apply, Esc to cancel"));
    QTest::keyClicks(input, QStringLiteral("75"));
    QTest::keyClick(input, Qt::Key_Return);
    QCOMPARE(Reading(window)->GetWidthPercent(), 75);
    QCOMPARE(zoom->text(), QStringLiteral("Width 75%"));
    QCOMPARE(settings_->GetReadingWidthPercent(), 75);
    QVERIFY(QApplication::focusWidget() == Reading(window));

    QTest::mouseClick(zoom, Qt::LeftButton);
    QTest::keyClicks(input, QStringLiteral("5"));
    QTest::keyClick(input, Qt::Key_Return);
    QCOMPARE(Reading(window)->GetWidthPercent(), 20);

    QTest::mouseClick(zoom, Qt::LeftButton);  // M14-01: wider than the window
    QTest::keyClicks(input, QStringLiteral("250"));
    QTest::keyClick(input, Qt::Key_Return);
    QCOMPARE(Reading(window)->GetWidthPercent(), 250);
    QCOMPARE(zoom->text(), QStringLiteral("Width 250%"));
    QTest::mouseClick(zoom, Qt::LeftButton);
    QTest::keyClicks(input, QStringLiteral("20"));
    QTest::keyClick(input, Qt::Key_Return);
    QCOMPARE(Reading(window)->GetWidthPercent(), 20);

    QTest::mouseClick(zoom, Qt::LeftButton);
    QTest::keyClicks(input, QStringLiteral("50"));
    QTest::keyClick(input, Qt::Key_Escape);
    QVERIFY(!input->isVisible());
    QCOMPARE(Reading(window)->GetWidthPercent(), 20);
    QCOMPARE(name->GetFullText(), Reading(window)->GetCurrentPath().GetName());  // back
    QVERIFY(QApplication::focusWidget() == Reading(window));
}

void TestMainWindow::zoomInput_menusAndKeys_startIt()
{
    // 「輸入比例…」 last in the display modes, 「輸入寬度…」 in the page width;
    // their key (input_zoom) none unless set.
    const QString album = Data(QStringLiteral("畫冊"));
    CreateImages(album, {QStringLiteral("001.png"), QStringLiteral("002.png")});
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    QCOMPARE(Menu(window, "menuDisplayMode")->actions().last(),
             Action(window, "action_preview_mode_input_zoom"));
    QCOMPARE(Menu(window, "menuPageWidth")->actions().last(),
             Action(window, "action_reading_mode_input_zoom"));
    QVERIFY(Action(window, "action_preview_mode_input_zoom")->shortcut().isEmpty());
    auto* input = window.findChild<QLineEdit*>(QStringLiteral("zoomInput"));
    EnterPreviewIn(window, album, 0);
    Action(window, "action_preview_mode_input_zoom")->trigger();
    QVERIFY(input->isVisible());
    QTest::keyClick(input, Qt::Key_Escape);
    QVERIFY(!input->isVisible());
    QTest::keyClick(Preview(window), Qt::Key_3);
    QVERIFY(window.IsReadingMode());
    Action(window, "action_reading_mode_input_zoom")->trigger();
    QVERIFY(input->isVisible());
    QCOMPARE(input->text(), QStringLiteral("100"));
    // Typing digits there does not change the mode (the keys 1, 2, 3).
    QTest::keyClicks(input, QStringLiteral("1"));
    QVERIFY(window.IsReadingMode());
    QCOMPARE(input->text(), QStringLiteral("1"));
}

void TestMainWindow::readingMode_pageSliderPressed_showsThePagesThumbnails()
{
    // As in the preview mode (docs/milestones/M14-reading-mode.md, 目前的頁與
    // 頁碼): a place for each page, the first on the left.
    const QString album = Data(QStringLiteral("條漫"));
    CreateImages(album, {QStringLiteral("001.png"), QStringLiteral("002.png"),
                         QStringLiteral("003.png"), QStringLiteral("004.png")});
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    EnterReadingIn(window, album, 0);
    PageSliderPreview* thumbnails = SliderThumbnails(window);
    PressSliderAtTheEnd(window);
    QSlider* slider = Slider(window);
    QVERIFY(slider->isSliderDown());
    QVERIFY(thumbnails->isVisible());
    QCOMPARE(thumbnails->GetTarget(), 3);
    QCOMPARE(thumbnails->GetPlaceText(thumbnails->GetPlaces().indexOf(3)), QStringLiteral("4"));
    slider->setSliderPosition(2);
    QCOMPARE(thumbnails->GetTarget(), 1);
    QTest::mouseRelease(slider, Qt::LeftButton);
    QVERIFY(!thumbnails->isVisible());
    QCOMPARE(Reading(window)->GetCurrentPage(), 1);
}

void TestMainWindow::readingMode_windowResizedWhileDraggingTheSlider_cancelsTheDrag()
{
    // As in the preview mode (M14-04).
    const QString album = Data(QStringLiteral("條漫"));
    CreateImages(album, {QStringLiteral("001.png"), QStringLiteral("002.png"),
                         QStringLiteral("003.png"), QStringLiteral("004.png")});
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    EnterReadingIn(window, album, 0);
    PageSliderPreview* thumbnails = SliderThumbnails(window);
    PressSliderAtTheEnd(window);
    QSlider* slider = Slider(window);
    QVERIFY(thumbnails->isVisible());

    window.resize(1000, 1000);
    QTRY_VERIFY(!thumbnails->isVisible());
    QVERIFY(!slider->isSliderDown());
    QTest::mouseRelease(slider, Qt::LeftButton);
    QCOMPARE(Reading(window)->GetCurrentPage(), 0);
    QCOMPARE(PageNumber(window)->text(), QStringLiteral("Page 1 of 4"));
}

void TestMainWindow::readingMode_goToPage_keysMoveTheSliderUntilEnter()
{
    // Ctrl+G, or a click on the page number: the page slider by the keys,
    // the view staying until Enter, which goes to the top of that page.
    const QString album = Data(QStringLiteral("條漫"));
    QStringList names;
    for (int i = 1; i <= 12; ++i) {
        names << QStringLiteral("%1.png").arg(i, 3, 10, QLatin1Char('0'));
    }
    CreateImages(album, names);
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    EnterReadingIn(window, album, 0);
    ReadingPanel* reading = Reading(window);
    QSlider* slider = Slider(window);
    const auto* page_name = window.findChild<ElidedLabel*>(QStringLiteral("pageNameLabel"));
    QTest::keyClick(reading, Qt::Key_G, Qt::ControlModifier);
    QVERIFY(slider->hasFocus());
    QVERIFY(SliderThumbnails(window)->isVisible());
    QVERIFY2(page_name->GetFullText().contains(QLatin1String("Enter")),
             qPrintable(page_name->GetFullText()));
    QTest::keyClick(slider, Qt::Key_End);
    QCOMPARE(PageNumber(window)->text(), QStringLiteral("Page 12 of 12"));
    QCOMPARE(reading->GetCurrentPage(), 0);  // until Enter
    QTest::keyClick(slider, Qt::Key_Return);
    QCOMPARE(reading->GetCurrentPage(), 11);
    QVERIFY(QApplication::focusWidget() == reading);

    // The page number clicked, digits typed.
    QTest::mouseClick(PageNumber(window), Qt::LeftButton);
    QVERIFY(slider->hasFocus());
    QTest::keyClicks(slider, QStringLiteral("5"));
    QTest::keyClick(slider, Qt::Key_Return);
    QCOMPARE(reading->GetCurrentPage(), 4);
    QCOMPARE(reading->GetScroll(),
             reading->GetLayout().ClampScroll(reading->GetLayout().GetPageTop(4)));
}

void TestMainWindow::readingMode_fileActions_onThePageAtTheMiddle()
{
    // docs/milestones/M14-reading-mode.md, 檔案操作 (待確認問題 8): the
    // preview mode's four, the keys' on the page at the middle of the view;
    // the thumbnail mode's own ones off.
    const QString album = Data(QStringLiteral("條漫"));
    CreateImages(album,
                 {QStringLiteral("001.png"), QStringLiteral("002.png"), QStringLiteral("003.png")});
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    EnterReadingIn(window, album, 0);
    for (const char* name : {"action_global_move_to_trash", "action_global_show_in_explorer",
                             "action_global_copy_image"}) {
        QVERIFY2(Action(window, name)->isEnabled(), name);
    }
    for (const char* name : {"action_global_rename", "action_global_cut", "action_global_copy",
                             "action_global_open_externally"}) {
        QVERIFY2(!Action(window, name)->isEnabled(), name);
    }
    QCOMPARE(window.GetFileActions().GetPreviewPage()->name, QStringLiteral("001.png"));
    QTest::keyClick(Reading(window), Qt::Key_Right);
    QTRY_COMPARE(window.GetFileActions().GetPreviewPage()->name, QStringLiteral("002.png"));
    QTest::keyClick(Reading(window), Qt::Key_Escape);
    QVERIFY(Action(window, "action_global_rename")->isEnabled());  // 002.png selected
}

void TestMainWindow::readingMode_imageRestored_goesToIt()
{
    // A deletion undone (FileActions::ImageRestored()): in the reading mode,
    // the page put back, at the top of the view; the preview mode stays as
    // it was (left).
    const QString album = Data(QStringLiteral("條漫"));
    CreateImages(album,
                 {QStringLiteral("001.png"), QStringLiteral("002.png"), QStringLiteral("003.png")});
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    EnterReadingIn(window, album, 0);
    emit window.GetFileActions().ImageRestored(VfsPath{album + QStringLiteral("/003.png"), {}});
    QTRY_COMPARE(Reading(window)->GetCurrentPage(), 2);
    QVERIFY(window.IsReadingMode());
    QVERIFY(Preview(window)->GetPagePath().host.isEmpty());
}

void TestMainWindow::readingMode_pageDeletedOrPutBack_statusBarCountFollows()
{
    // A page deleted (the next one in its place) or put back (at its place
    // again): the current page keeps its number, and the count of the status
    // bar follows the listing (M14-05).
    const QString album = Data(QStringLiteral("條漫"));
    CreateImages(album,
                 {QStringLiteral("001.png"), QStringLiteral("002.png"), QStringLiteral("003.png")});
    const QString aside = Data(QStringLiteral("暫放"));
    QVERIFY(QDir().mkpath(aside));
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    EnterReadingIn(window, album, 1);
    QCOMPARE(PageNumber(window)->text(), QStringLiteral("Page 2 of 3"));
    QSignalSpy ready(&window.GetNavigator(), &ContentNavigator::ItemsReady);

    QVERIFY(QFile::rename(album + QStringLiteral("/002.png"), aside + QStringLiteral("/002.png")));
    window.GetNavigator().Refresh();
    QVERIFY(ready.wait());
    QCOMPARE(Reading(window)->GetCurrentPath().GetName(), QStringLiteral("003.png"));
    QCOMPARE(PageNumber(window)->text(), QStringLiteral("Page 2 of 2"));

    QVERIFY(QFile::rename(aside + QStringLiteral("/002.png"), album + QStringLiteral("/002.png")));
    emit window.GetFileActions().ImageRestored(VfsPath{album + QStringLiteral("/002.png"), {}});
    window.GetNavigator().Refresh();
    QVERIFY(ready.wait());
    QCOMPARE(Reading(window)->GetCurrentPath().GetName(), QStringLiteral("002.png"));
    QCOMPARE(PageNumber(window)->text(), QStringLiteral("Page 2 of 3"));
}

void TestMainWindow::openFolder_withImages_itsFirstImageInTheModeSet()
{
    // M14-07: a folder opened (here from the command line) that has images
    // shows its first one in the mode set, once listed.
    const QString album = Data(QStringLiteral("畫冊"));
    CreateImages(album, {QStringLiteral("001.png"), QStringLiteral("002.png")});
    {
        settings_->SetOpenFolderMode(ViewMode::Preview);
        MainWindow window(*settings_, paths_);
        window.resize(800, 600);
        OpenAndWait(window, {album});
        QVERIFY(window.IsPreviewMode());
        QCOMPARE(Preview(window)->GetPagePath().host, album + QStringLiteral("/001.png"));
    }
    {
        settings_->SetOpenFolderMode(ViewMode::Reading);
        MainWindow window(*settings_, paths_);
        window.resize(800, 600);
        OpenAndWait(window, {album});
        QVERIFY(window.IsReadingMode());
        QTRY_COMPARE(Reading(window)->GetCurrentPath().GetName(), QStringLiteral("001.png"));
    }
    {
        settings_->SetOpenFolderMode(ViewMode::Thumbnail);
        MainWindow window(*settings_, paths_);
        window.resize(800, 600);
        OpenAndWait(window, {album});
        QVERIFY(IsThumbnailMode(window));
    }
}

void TestMainWindow::openFolder_withoutImages_theThumbnails()
{
    // Only folders in it (images in its subfolders do not count): the
    // thumbnails, whatever the mode set (M14-07).
    settings_->SetOpenFolderMode(ViewMode::Preview);
    const QString shelf = Data(QStringLiteral("書架"));
    CreateImages(shelf + QStringLiteral("/第1卷"), {QStringLiteral("001.png")});
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    OpenAndWait(window, {shelf});
    QVERIFY(IsThumbnailMode(window));
    QCOMPARE(window.GetNavigator().GetLocation().host, shelf);
}

void TestMainWindow::openFolder_enteredInTheThumbnails_butNotGoingUp()
{
    // Enter on a folder in the thumbnails opens it as set (M14-07); going up
    // (Backspace) is no opening: the thumbnails.
    settings_->SetOpenFolderMode(ViewMode::Preview);
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    NavigateAndWait(window, Data(QStringLiteral("作品A")));
    QVERIFY(IsThumbnailMode(window));
    ShowWithFocusInList(window);
    QListView* list = List(window);
    list->setCurrentIndex(list->model()->index(0, 0));  // 第1話
    QSignalSpy ready(&window.GetNavigator(), &ContentNavigator::ItemsReady);
    QTest::keyClick(list, Qt::Key_Return);
    QVERIFY(ready.wait());
    QVERIFY(window.IsPreviewMode());
    QCOMPARE(Preview(window)->GetPagePath().host, Data(QStringLiteral("作品A/第1話/001.jpg")));
    QTest::keyClick(Preview(window), Qt::Key_Escape);  // back to its thumbnails
    QVERIFY(IsThumbnailMode(window));
    QTest::keyClick(List(window), Qt::Key_Backspace);
    QVERIFY(ready.wait());
    QCOMPARE(window.GetNavigator().GetLocation().host, Data(QStringLiteral("作品A")));
    QVERIFY(IsThumbnailMode(window));
}

void TestMainWindow::openFolder_bookReadLast_continuesAtThePageReadTo()
{
    // docs/milestones/M30-startup-history.md, M30-14: the book read last (its
    // page marked on it), opened in the thumbnails: at the page read to, in
    // the mode folders open in, with a hint; another book at its first page.
    const QString first = Data(QStringLiteral("系列/第1卷"));
    const QString second = Data(QStringLiteral("系列/第2卷"));
    CreateImages(first,
                 {QStringLiteral("001.png"), QStringLiteral("002.png"), QStringLiteral("003.png")});
    CreateImages(second, {QStringLiteral("001.png"), QStringLiteral("002.png")});
    settings_->SetOpenFolderMode(ViewMode::Preview);
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    window.GetReadingHistory().Update(VfsPath{first, QString()}, QStringLiteral("002.png"), 1, 3);
    NavigateAndWait(window, Data(QStringLiteral("系列")));
    ShowWithFocusInList(window);
    QSignalSpy ready(&window.GetNavigator(), &ContentNavigator::ItemsReady);

    List(window)->setCurrentIndex(List(window)->model()->index(0, 0));  // 第1卷
    QTest::keyClick(List(window), Qt::Key_Return);
    QVERIFY(ready.wait());
    QVERIFY(window.IsPreviewMode());
    QCOMPARE(Preview(window)->GetPagePath().GetName(), QStringLiteral("002.png"));
    QVERIFY2(Toasts(window).contains(QStringLiteral("Continuing at page 2, where you read to")),
             qPrintable(Toasts(window).join(u'|')));

    QTest::keyClick(Preview(window), Qt::Key_Escape);
    QTest::keyClick(List(window), Qt::Key_Backspace);
    QVERIFY(ready.wait());
    List(window)->setCurrentIndex(List(window)->model()->index(1, 0));  // 第2卷
    QTest::keyClick(List(window), Qt::Key_Return);
    QVERIFY(ready.wait());
    QVERIFY(window.IsPreviewMode());
    QCOMPARE(Preview(window)->GetPagePath().GetName(), QStringLiteral("001.png"));
}

void TestMainWindow::openFolder_bookReadLastInTheOtherModes_continuesThere()
{
    // M30-14: folders open in the reading mode: at the page read to there;
    // in the thumbnails: its thumbnails, the page read to chosen.
    const QString book = Data(QStringLiteral("系列/第1卷"));
    CreateUprightImages(
        book, {QStringLiteral("001.png"), QStringLiteral("002.png"), QStringLiteral("003.png")});
    for (const ViewMode mode : {ViewMode::Reading, ViewMode::Thumbnail}) {
        settings_->SetOpenFolderMode(mode);
        MainWindow window(*settings_, paths_);
        window.resize(800, 600);
        window.GetReadingHistory().Update(VfsPath{book, QString()}, QStringLiteral("003.png"), 2,
                                          3);
        NavigateAndWait(window, Data(QStringLiteral("系列")));
        ShowWithFocusInList(window);
        QSignalSpy ready(&window.GetNavigator(), &ContentNavigator::ItemsReady);
        List(window)->setCurrentIndex(List(window)->model()->index(0, 0));
        QTest::keyClick(List(window), Qt::Key_Return);
        QVERIFY(ready.wait());
        if (mode == ViewMode::Reading) {
            QVERIFY(window.IsReadingMode());
            QTRY_COMPARE(Reading(window)->GetCurrentPage(), 2);
            QVERIFY(
                Toasts(window).contains(QStringLiteral("Continuing at page 3, where you read to")));
        } else {
            QVERIFY(IsThumbnailMode(window));
            QCOMPARE(window.GetNavigator().GetLocation().host, book);
            QCOMPARE(List(window)->currentIndex().data().toString(), QStringLiteral("003.png"));
            QVERIFY(List(window)->selectionModel()->isSelected(List(window)->currentIndex()));
            QVERIFY(Toasts(window).contains(QStringLiteral("Read to page 3 last time")));
        }
    }
}

void TestMainWindow::openFolder_bookReadToTheEnd_fromItsFirstPage()
{
    // M30-14, M30-15: read to the end, the book read last opens again from
    // its first page, as any other, without the hint.
    const QString book = Data(QStringLiteral("系列/第1卷"));
    CreateImages(book,
                 {QStringLiteral("001.png"), QStringLiteral("002.png"), QStringLiteral("003.png")});
    settings_->SetOpenFolderMode(ViewMode::Preview);
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    window.GetReadingHistory().Update(VfsPath{book, QString()}, QStringLiteral("003.png"), 2, 3,
                                      ReadingHistory::Mode::Preview, true);
    NavigateAndWait(window, Data(QStringLiteral("系列")));
    ShowWithFocusInList(window);
    QSignalSpy ready(&window.GetNavigator(), &ContentNavigator::ItemsReady);
    List(window)->setCurrentIndex(List(window)->model()->index(0, 0));
    QTest::keyClick(List(window), Qt::Key_Return);
    QVERIFY(ready.wait());
    QVERIFY(window.IsPreviewMode());
    QCOMPARE(Preview(window)->GetPagePath().GetName(), QStringLiteral("001.png"));
    for (const QString& toast : Toasts(window)) {
        QVERIFY2(!toast.startsWith(QStringLiteral("Continuing")), qPrintable(toast));
    }
}

void TestMainWindow::reportOutOfMemory_pagesAndArchiveContentsCached_theCachesLetGo()
{
    // docs/milestones/M19-linux-cross-platform.md, 系統記憶體不足時: memory
    // low (here an allocation that failed), the page cache keeps only the
    // pages kept, the reading mode's too, and the contents of solid archives
    // go (the thumbnails: test_ThumbnailService).
    const auto restore = qScopeGuard([] { ArchiveDataCache::Instance().SetLowMemory(false); });
    MainWindow window(*settings_, paths_);
    ImageCache& cache = *Preview(window)->GetSharedCache();
    const ImageCache::Key key{VfsPath{QStringLiteral("D:/manga/001.jpg"), QString()}, 1000,
                              QDateTime(QDate(2026, 11, 28), QTime(12, 0), QTimeZone::UTC)};
    LoadedPage page;
    page.path = key.path;
    page.image = LoadedImage{};
    page.scaled = QImage(64, 64, QImage::Format_RGB32);
    cache.Insert(key, page);
    ArchiveDataCache::Instance().Insert(QStringLiteral("solid.7z"), 0, QByteArray(100, 'a'), 0);
    QVERIFY(cache.Contains(key));

    window.GetMemoryWatch().ReportOutOfMemory();
    QVERIFY(!cache.Contains(key));
    QVERIFY(!ArchiveDataCache::Instance().Contains(QStringLiteral("solid.7z"), 0));
}

void TestMainWindow::openLogFolder_opened_opensTheLogFolder()
{
    // Help → Open Log Folder, with the system's program (SystemOpen, M20-R4,
    // docs/milestones/M21-post-1.0-fixes.md).
    QList<QUrl> opened;
    SystemOpen::SetOpenerForTesting([&opened](const QUrl& url) {
        opened << url;
        return true;
    });
    const auto reset = qScopeGuard([] { SystemOpen::SetOpenerForTesting({}); });
    MainWindow window(*settings_, paths_);

    Action(window, "actionOpenLogFolder")->trigger();

    QCOMPARE(opened, QList<QUrl>{QUrl::fromLocalFile(paths_.GetLogDir())});
}

void TestMainWindow::openLogFolder_notOpened_saysWhereItIs()
{
    // No program to open it (WSL, M20-01): a message with where it is, not
    // nothing at all.
    SystemOpen::SetOpenerForTesting([](const QUrl&) { return false; });
    const auto reset = qScopeGuard([] { SystemOpen::SetOpenerForTesting({}); });
    MainWindow window(*settings_, paths_);
    QString text;
    QTimer closer;  // the message waits in a loop of its own
    closer.setInterval(10);
    QObject::connect(&closer, &QTimer::timeout, [&text, &closer] {
        if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) {
            closer.stop();
            text = box->text();
            box->accept();
        }
    });
    closer.start();
    QTest::ignoreMessage(
        QtWarningMsg, QRegularExpression(QStringLiteral("Cannot open with the system's program")));

    Action(window, "actionOpenLogFolder")->trigger();  // returns when closed

    QVERIFY2(text.startsWith(QStringLiteral("The log folder could not be opened.\n")),
             qPrintable(text));
    QVERIFY2(text.endsWith(QDir::toNativeSeparators(paths_.GetLogDir())), qPrintable(text));
}

void TestMainWindow::dataFiles_ofALaterVersionAtStart_toldNotSaved()
{
    // Why their changes are not written (docs/milestones/M31-bug-fixes.md).
    QVERIFY(QDir().mkpath(paths_.GetDataDir()));
    const auto write = [this](const QString& name, const QJsonObject& root) {
        QFile file(QDir(paths_.GetDataDir()).filePath(name));
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write(QJsonDocument(root).toJson());
    };
    write(QStringLiteral("bookmarks.json"),
          QJsonObject{{QStringLiteral("version"), QStringLiteral("2.0")},
                      {QStringLiteral("bar"), QJsonArray{}}});
    write(QStringLiteral("history.json"),
          QJsonObject{{QStringLiteral("version"), QStringLiteral("2.0")},
                      {QStringLiteral("entries"), QJsonArray{}}});
    MainWindow window(*settings_, paths_);
    const QStringList toasts = Toasts(window);
    QCOMPARE(toasts.size(), 2);
    for (const QString& toast : toasts) {
        QVERIFY2(toast.contains(QStringLiteral("later version")), qPrintable(toast));
    }
}

void TestMainWindow::bookmarks_invalidAtStart_toldWithTheBackupName()
{
    // docs/milestones/M31-bug-fixes.md: where the file went.
    QVERIFY(QDir().mkpath(paths_.GetDataDir()));
    QFile file(QDir(paths_.GetDataDir()).filePath(QStringLiteral("bookmarks.json")));
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write("not JSON");
    file.close();
    MainWindow window(*settings_, paths_);
    QCOMPARE(Toasts(window).size(), 1);
    QVERIFY2(Toasts(window).first().contains(QStringLiteral("bookmarks.json.bad-")),
             qPrintable(Toasts(window).first()));
}

void TestMainWindow::settings_unreadableAtStart_toldNotSaved()
{
    // docs/milestones/M31-bug-fixes.md: a folder where the file is.
    const QString path = dir_->filePath(QStringLiteral("unreadable/settings.json"));
    QVERIFY(QDir().mkpath(path));
    Settings settings(path);
    settings.Load();
    MainWindow window(settings, paths_);
    QCOMPARE(Toasts(window).size(), 1);
    QVERIFY2(Toasts(window).first().contains(QStringLiteral("settings file cannot be read")),
             qPrintable(Toasts(window).first()));
}

void TestMainWindow::settings_cannotBeWritten_toldOnce()
{
    // Told once, not at each save (docs/milestones/M31-bug-fixes.md): its
    // folder taken by a file, written nowhere.
    QFile blocker(dir_->filePath(QStringLiteral("blocker")));
    QVERIFY(blocker.open(QIODevice::WriteOnly));
    blocker.close();
    Settings settings(dir_->filePath(QStringLiteral("blocker/settings.json")));
    settings.Load();
    MainWindow window(settings, paths_);
    window.show();
    window.close();  // saved as it closes
    window.show();
    window.close();
    QCOMPARE(Toasts(window).size(), 1);
    QVERIFY2(Toasts(window).first().contains(QStringLiteral("settings cannot be saved")),
             qPrintable(Toasts(window).first()));
}

void TestMainWindow::dataFiles_cannotBeWritten_toldOnceAndTriedAgainAtClose()
{
    // Told once each, and written as the window closes once they can be
    // (docs/milestones/M31-bug-fixes.md): a folder where each file goes.
    const QString bookmarks = QDir(paths_.GetDataDir()).filePath(QStringLiteral("bookmarks.json"));
    const QString history = QDir(paths_.GetDataDir()).filePath(QStringLiteral("history.json"));
    MainWindow window(*settings_, paths_);
    QVERIFY(QDir().mkpath(bookmarks));
    QVERIFY(QDir().mkpath(history));
    const VfsPath book{Data(QStringLiteral("作品A")), QString()};
    window.GetBookmarks().AddBookmark(QStringLiteral("作品A"), book, std::nullopt,
                                      BookmarkStore::kBar);
    window.GetBookmarks().AddBookmark(QStringLiteral("作品B"), book, std::nullopt,
                                      BookmarkStore::kBar);
    window.GetReadingHistory().Update(book, QStringLiteral("1.png"), 0, 3);
    window.GetReadingHistory().SaveNow();
    window.GetReadingHistory().Update(book, QStringLiteral("2.png"), 1, 3);
    window.GetReadingHistory().SaveNow();
    QCOMPARE(Toasts(window).size(), 2);
    QVERIFY(QDir().rmdir(bookmarks));
    QVERIFY(QDir().rmdir(history));
    window.show();
    window.close();
    QVERIFY(QFileInfo(bookmarks).isFile());
    QVERIFY(QFileInfo(history).isFile());
}

void TestMainWindow::switchMode_imageInASubfolderResult_itsFoldersPages_data()
{
    QTest::addColumn<QString>("action");
    QTest::newRow("preview (2)") << QStringLiteral("action_global_toggle_preview_mode");
    QTest::newRow("reading (3)") << QStringLiteral("action_global_toggle_reading_mode");
}

void TestMainWindow::switchMode_imageInASubfolderResult_itsFoldersPages()
{
    // As a double click opens it (docs/milestones/M31-bug-fixes.md): an
    // image in a subfolder, a result of a search of the subfolders, opens the
    // pages of its folder; back, the results again.
    QFETCH(QString, action);
    CreateImages(Data(QStringLiteral("作品A/第3話")),
                 {QStringLiteral("001.png"), QStringLiteral("002.png")});
    settings_->SetSearchOptions(SearchOptions{true, SearchKind::All});
    MainWindow window(*settings_, paths_);
    NavigateAndWait(window, Data(QStringLiteral("作品A")));
    auto* panel = window.findChild<ThumbnailPanel*>();
    QSignalSpy finished(&window.GetSubfolderSearch(), &SubfolderSearch::Finished);
    Action(window, "action_thumbnail_mode_search")->trigger();
    panel->SetFilterText(QStringLiteral("002"));
    QVERIFY(finished.wait());
    const VfsPath image{Data(QStringLiteral("作品A/第3話/002.png")), QString()};
    panel->SelectItems(QList<VfsPath>{image});
    QSignalSpy ready(&window.GetNavigator(), &ContentNavigator::ItemsReady);
    Action(window, qPrintable(action))->trigger();
    QVERIFY(ready.wait());
    QCOMPARE(window.GetNavigator().GetLocation(),
             (VfsPath{Data(QStringLiteral("作品A/第3話")), QString()}));
    if (action.contains(QLatin1String("preview"))) {
        QTRY_VERIFY(window.IsPreviewMode());
        QTRY_COMPARE(Preview(window)->GetPagePath(), image);
    } else {
        QTRY_VERIFY(window.IsReadingMode());
        QTRY_COMPARE(Reading(window)->GetCurrentPath(), image);
    }
    Action(window, "action_global_go_back")->trigger();
    QVERIFY(ready.wait());
    QCOMPARE(window.GetNavigator().GetLocation(),
             (VfsPath{Data(QStringLiteral("作品A")), QString()}));
    QVERIFY(panel->IsShowingSubfolderResults());
}

void TestMainWindow::resultsTag_textWithAnAmpersand_shownAsWritten()
{
    // The text searched for, as typed: "&" no mnemonic (docs/milestones/
    // M31-bug-fixes.md).
    ResultsTag tag;
    tag.SetResults(QStringLiteral("A&B"), 0, 3);
    auto* button = tag.findChild<QToolButton*>(QStringLiteral("resultsTagButton"));
    QVERIFY(button != nullptr);
    QVERIFY2(button->text().startsWith(QStringLiteral("A&&B")), qPrintable(button->text()));
}

void TestMainWindow::bookmarksForDrag_imageInASubfolderResult_itsPage()
{
    // An image in a subfolder, a result of a search of the subfolders,
    // dragged to the bookmarks bar: a bookmark of its page, its folder the
    // book, as its own pages count it (docs/milestones/M31-bug-fixes.md).
    CreateImages(Data(QStringLiteral("作品A/第3話")),
                 {QStringLiteral("001.png"), QStringLiteral("002.png")});
    settings_->SetSearchOptions(SearchOptions{true, SearchKind::All});
    MainWindow window(*settings_, paths_);
    NavigateAndWait(window, Data(QStringLiteral("作品A")));
    auto* panel = window.findChild<ThumbnailPanel*>();
    QSignalSpy finished(&window.GetSubfolderSearch(), &SubfolderSearch::Finished);
    Action(window, "action_thumbnail_mode_search")->trigger();
    panel->SetFilterText(QStringLiteral("002"));
    QVERIFY(finished.wait());
    const VfsPath image{Data(QStringLiteral("作品A/第3話/002.png")), QString()};
    std::optional<VfsNode> node;
    for (const VfsNode& shown : panel->GetShownNodes()) {
        if (shown.path == image) {
            node = shown;
        }
    }
    QVERIFY(node.has_value());
    const QList<BookmarkBar::NewBookmark> adds = window.BookmarksForDrag({*node});
    QCOMPARE(adds.size(), 1);
    QCOMPARE(adds[0].location, (VfsPath{Data(QStringLiteral("作品A/第3話")), QString()}));
    QVERIFY(adds[0].page.has_value());
    QCOMPARE(adds[0].page->name, QStringLiteral("002.png"));
    QCOMPARE(adds[0].page->index, 1);
    QCOMPARE(adds[0].name, QStringLiteral("第3話 (2/2)"));
}

void TestMainWindow::folderTree_find_matchShownLater_noLongerSaysNone()
{
    // None matching, then a folder that matches shown (its folder expanded):
    // the field no longer framed, as the count says (docs/milestones/
    // M31-bug-fixes.md).
    const QString series = Data(QStringLiteral("series"));
    CreateImages(series + QStringLiteral("/vol1"), {QStringLiteral("001.png")});
    CreateImages(series + QStringLiteral("/bonus/extra"), {QStringLiteral("001.png")});
    settings_->SetOpenFolderMode(ViewMode::Thumbnail);
    MainWindow window(*settings_, paths_);
    window.resize(900, 600);
    window.SetFolderTreeRoots({{VfsPath{data_->path(), QString()}, QStringLiteral("Data")}});
    auto* tree = window.findChild<QTreeView*>(QStringLiteral("folderTree"));
    auto* find_bar = window.findChild<TreeFindBar*>(QStringLiteral("treeFindBar"));
    NavigateAndWait(window, series + QStringLiteral("/vol1"));
    ShowWithFocusInList(window);
    Action(window, "action_global_toggle_folder_tree")->trigger();
    const VfsPath bonus{series + QStringLiteral("/bonus"), QString()};
    QTRY_VERIFY(window.GetFolderTreeModel().IndexOf(bonus).isValid());
    QTRY_VERIFY(IsTreeDrawn(window));
    QVERIFY(!tree->isExpanded(window.GetFolderTreeModel().IndexOf(bonus)));
    QTest::keyClick(tree, Qt::Key_F, Qt::ControlModifier);
    QTest::keyClicks(find_bar->GetField(), QStringLiteral("extra"));
    QVERIFY(find_bar->IsNoMatch());
    tree->expand(window.GetFolderTreeModel().IndexOf(bonus));
    QTRY_VERIFY(window.GetFolderTreeModel()
                    .IndexOf(VfsPath{series + QStringLiteral("/bonus/extra"), QString()})
                    .isValid());
    QTRY_VERIFY(!find_bar->IsNoMatch());
}

void TestMainWindow::folderTree_refresh_drivesReadAgain()
{
    // F5: a drive connected since is in the tree, one removed gone (docs/
    // milestones/M31-bug-fixes.md); the others as they were.
    QTemporaryDir other;
    QVERIFY(other.isValid());
    QList<FolderTreeModel::Root> roots{{VfsPath{data_->path(), QString()}, QStringLiteral("Data")}};
    MainWindow window(*settings_, paths_);
    window.SetFolderTreeRootsSource([&roots] { return roots; });
    NavigateAndWait(window, Data(QStringLiteral("作品A")));
    QCOMPARE(window.GetFolderTreeModel().rowCount(), 1);
    roots.append({VfsPath{other.path(), QString()}, QStringLiteral("Other")});
    Action(window, "action_global_refresh")->trigger();
    QTRY_COMPARE(window.GetFolderTreeModel().rowCount(), 2);
    QCOMPARE(window.GetFolderTreeModel().index(1, 0).data().toString(), QStringLiteral("Other"));
    roots.removeLast();
    Action(window, "action_global_refresh")->trigger();
    QTRY_COMPARE(window.GetFolderTreeModel().rowCount(), 1);
}

void TestMainWindow::folderTree_locationOnADriveNotInTheTree_drivesReadAgain()
{
    // Opened on a drive the tree does not have (connected since): the
    // drives read again, it is there (docs/milestones/M31-bug-fixes.md).
    QTemporaryDir other;
    QVERIFY(other.isValid());
    CreateImages(other.filePath(QStringLiteral("book")), {QStringLiteral("001.png")});
    QList<FolderTreeModel::Root> roots{{VfsPath{data_->path(), QString()}, QStringLiteral("Data")}};
    MainWindow window(*settings_, paths_);
    window.SetFolderTreeRootsSource([&roots] { return roots; });
    NavigateAndWait(window, Data(QStringLiteral("作品A")));
    roots.append({VfsPath{other.path(), QString()}, QStringLiteral("Other")});
    NavigateAndWait(window, other.filePath(QStringLiteral("book")));
    QTRY_COMPARE(window.GetFolderTreeModel().rowCount(), 2);
}

void TestMainWindow::renameAndMove_inTsuzuku_historyAndBookmarksFollow()
{
    // docs/milestones/M31-bug-fixes.md: renamed in Tsuzuku, undone, then
    // moved (as dragged into a folder): the reading history and the
    // bookmarks by the new paths, the bookmark's name as the user has it.
    const QString book = Data(QStringLiteral("作品A/第3話"));
    CreateImages(book, {QStringLiteral("001.png"), QStringLiteral("002.png")});
    QVERIFY(QDir().mkpath(Data(QStringLiteral("書架"))));
    MainWindow window(*settings_, paths_);
    NavigateAndWait(window, Data(QStringLiteral("作品A")));
    window.GetReadingHistory().Update(VfsPath{book, QString()}, QStringLiteral("002.png"), 1, 2);
    window.GetBookmarks().AddBookmark(QStringLiteral("第3話"), VfsPath{book, QString()},
                                      std::nullopt, BookmarkStore::kBar);
    const auto history_at = [&window] {
        return window.GetReadingHistory().GetEntries().first().location.host;
    };
    const auto bookmark_at = [&window] {
        return window.GetBookmarks().GetBar().children.first().location.host;
    };
    const QString renamed = Data(QStringLiteral("作品A/第03話"));
    window.GetFileActions().Rename(VfsPath{book, QString()}, QStringLiteral("第3話"),
                                   QStringLiteral("第03話"));
    QTRY_VERIFY(QFileInfo::exists(renamed));
    QTRY_COMPARE(history_at(), renamed);
    QCOMPARE(bookmark_at(), renamed);
    QCOMPARE(window.GetBookmarks().GetBar().children.first().name, QStringLiteral("第3話"));
    Action(window, "action_global_undo")->trigger();
    QTRY_VERIFY(QFileInfo::exists(book));
    QTRY_COMPARE(history_at(), book);
    QCOMPARE(bookmark_at(), book);
    const QString moved = Data(QStringLiteral("書架/第3話"));
    window.GetFileActions().MoveInto({VfsPath{book, QString()}},
                                     VfsPath{Data(QStringLiteral("書架")), QString()});
    QTRY_VERIFY(QFileInfo::exists(moved));
    QTRY_COMPARE(history_at(), moved);
    QCOMPARE(bookmark_at(), moved);
}

void TestMainWindow::errorList_brokenFileRenamed_countedOnce()
{
    // Renamed (deleted, moved away) after its error: the folder listed again
    // without the old name, which is counted no more (docs/milestones/
    // M31-bug-fixes.md); its error by its new name, once.
    const QString album = Data(QStringLiteral("畫冊"));
    CreateImages(album, {QStringLiteral("001.png")});
    QVERIFY(QFile::copy(TestImagePath(QStringLiteral("broken/jpeg-corrupt.jpg")),
                        album + QStringLiteral("/002.jpg")));
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    auto* list = window.findChild<ErrorListDialog*>();
    NavigateAndWait(window, album);
    ShowWithFocusInList(window);
    QTRY_COMPARE(list->GetCount(), 1);
    window.GetFileActions().Rename(VfsPath{album + QStringLiteral("/002.jpg"), QString()},
                                   QStringLiteral("002.jpg"), QStringLiteral("003.jpg"));
    QTRY_VERIFY(QFileInfo::exists(album + QStringLiteral("/003.jpg")));
    QTRY_VERIFY2(list->GetText().contains(QStringLiteral("003.jpg")), qPrintable(list->GetText()));
    QVERIFY2(!list->GetText().contains(QStringLiteral("002.jpg")), qPrintable(list->GetText()));
    QCOMPARE(list->GetCount(), 1);
}

void TestMainWindow::errorList_brokenImageInASubfolderResult_countedWhileShown()
{
    // A broken image among the results of a search of the subfolders:
    // counted as the location's are; not once the search is closed (docs/
    // milestones/M31-bug-fixes.md).
    const QString album = Data(QStringLiteral("畫冊"));
    CreateImages(album + QStringLiteral("/第3話"), {QStringLiteral("001.png")});
    QVERIFY(QFile::copy(TestImagePath(QStringLiteral("broken/jpeg-corrupt.jpg")),
                        album + QStringLiteral("/第3話/002.jpg")));
    settings_->SetSearchOptions(SearchOptions{true, SearchKind::All});
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    auto* list = window.findChild<ErrorListDialog*>();
    NavigateAndWait(window, album);
    ShowWithFocusInList(window);
    QTRY_VERIFY(!window.IsLoading());
    QCOMPARE(list->GetCount(), 0);
    auto* panel = window.findChild<ThumbnailPanel*>();
    QSignalSpy finished(&window.GetSubfolderSearch(), &SubfolderSearch::Finished);
    Action(window, "action_thumbnail_mode_search")->trigger();
    panel->SetFilterText(QStringLiteral("002"));
    QVERIFY(finished.wait());
    QTRY_COMPARE(list->GetCount(), 1);
    panel->CloseSearch();
    QTRY_COMPARE(list->GetCount(), 0);
}

void TestMainWindow::errorList_searchResultsShown_checkNotStartedAgain()
{
    // The rows follow the results shown, a batch every 0.2 s while a search
    // walks and a key typed: the background check of the location's items
    // started again each time, those being read thrown away (code review).
    const QString album = Data(QStringLiteral("畫冊"));
    CreateImages(album, {QStringLiteral("001.png"), QStringLiteral("002.png")});
    QVERIFY(QFile::copy(TestImagePath(QStringLiteral("broken/jpeg-corrupt.jpg")),
                        album + QStringLiteral("/003.jpg")));
    MainWindow window(*settings_, paths_);
    window.resize(800, 600);
    auto* list = window.findChild<ErrorListDialog*>();
    NavigateAndWait(window, album);
    ShowWithFocusInList(window);
    QTRY_VERIFY(!window.IsLoading());
    Action(window, "action_global_show_error_list")->trigger();
    QTRY_COMPARE(list->GetCount(), 1);
    QTRY_VERIFY(!window.GetThumbnailService().IsChecking());
    QSignalSpy progress(&window.GetThumbnailService(), &ThumbnailService::CheckProgress);
    auto* panel = window.findChild<ThumbnailPanel*>();
    Action(window, "action_thumbnail_mode_search")->trigger();
    panel->SetFilterText(QStringLiteral("00"));
    QTRY_COMPARE(panel->GetShownNodes().size(), 3);
    panel->SetFilterText(QStringLiteral("003"));
    QTRY_COMPARE(panel->GetShownNodes().size(), 1);
    QCOMPARE(progress.count(), 0);
    QCOMPARE(list->GetCount(), 1);
}

}  // namespace tsuzuku

QTEST_MAIN(tsuzuku::TestMainWindow)
#include "test_MainWindow.moc"
