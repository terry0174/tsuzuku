#include <QAbstractItemView>
#include <QAbstractScrollArea>
#include <QApplication>
#include <QBoxLayout>
#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDir>
#include <QDoubleSpinBox>
#include <QFile>
#include <QFont>
#include <QFormLayout>
#include <QHeaderView>
#include <QJsonArray>
#include <QJsonObject>
#include <QKeyEvent>
#include <QKeySequence>
#include <QKeySequenceEdit>
#include <QLabel>
#include <QLineEdit>
#include <QLocale>
#include <QMessageBox>
#include <QPushButton>
#include <QRadioButton>
#include <QScopeGuard>
#include <QScreen>
#include <QScrollArea>
#include <QScrollBar>
#include <QSet>
#include <QSignalSpy>
#include <QSlider>
#include <QSpinBox>
#include <QStackedWidget>
#include <QStyle>
#include <QTemporaryDir>
#include <QTest>
#include <QTextLayout>
#include <QThread>
#include <QToolButton>
#include <QTranslator>
#include <QTreeWidget>
#include <QWheelEvent>
#include <QWindow>
#include <QtMath>

#include <algorithm>
#include <functional>
#include <memory>
#include <optional>
#include <tuple>
#include <utility>

#include "core/KeyboardShortcutManager.h"
#include "core/PerformancePreset.h"
#include "core/QtPlatform.h"
#include "core/Settings.h"
#include "core/ShortcutFile.h"
#include "core/UiLanguage.h"
#include "core/WindowLayout.h"
#include "image/AnimationPlayer.h"
#include "ui/Appearance.h"
#include "ui/CategoryList.h"
#include "ui/DirectionPicture.h"
#include "ui/MemoryUsageView.h"
#include "ui/OverlayScrollBar.h"
#include "ui/SettingsDialog.h"
#include "ui/ShortcutsPage.h"
#include "ui/Theme.h"

namespace tsuzuku {

namespace {

// A preset's values: none would be empty values, a failed comparison, not an
// assert stopping the test (a Debug build's dialog).
PerformanceValues PresetValues(PerformancePreset preset)
{
    return ValuesOf(preset).value_or(PerformanceValues{});
}

// A note whose line is as long as a page is wide: beside a scroll bar, it
// wraps to a second line. The notes of the dialog wrap where their fonts
// say, which differ between the platforms of the tests.
class NoteAsWideAsThePage : public QWidget {
public:
    explicit NoteAsWideAsThePage(int page_width) : page_width_(page_width) {}

    bool hasHeightForWidth() const override { return true; }
    int heightForWidth(int width) const override { return width < page_width_ ? 2 * kLine : kLine; }
    QSize sizeHint() const override { return {0, kLine}; }

private:
    static constexpr int kLine = 20;
    int page_width_;
};

}  // namespace

class TestSettingsDialog : public QObject {
    Q_OBJECT

private slots:
    void init();
    void construct_withoutShortcuts_theOtherCategoriesInTheirOrder();
    void tabs_eachSettingIsOnTheTabOfWhatItIsFor();
    void general_openImageMode_thePreviewOrTheReadingMode();
    void general_openFolderMode_theThreeModes();
    void general_showHiddenItems_isAppliedAtOnce();
    void general_readingHistoryLimit_isWrittenAndRestored();
    void general_startup_threeChoicesFirstInOpening();
    void fileOperations_programs_addRemoveMoveAndRename();
    void controls_showTheSettings();
    void appearance_changes_areWrittenAndSignalled();
    void thumbnails_changes_areWrittenAndSignalled();
    void preview_changes_areWrittenAndSignalled();
    void general_layout_firstOfViewingABoxForEachBarWrittenAtOnce();
    void general_sliderThumbnails_areNamedForGoingToAPage();
    void general_interpolation_isListedWithSpeedAndQualityAndApplied();
    void general_shrinkOnly_underTheInterpolationAppliedAtOnce();
    void general_background_underTheShrinkOnlyWithItsSwatch();
    void general_background_aColourOfTheList_writtenAtOnce();
    void general_background_custom_pickedFromTheColourNow();
    void general_background_pickCancelled_staysAsItWas();
    void general_background_swatch_picksAColourOfItsOwn();
    void general_previousFolderPage_underAfterTheLastPageWrittenAndRestored();
    void general_previousFolderPage_onlyWhenGoingToTheNextFolder();
    void general_previousFolderPage_chineseWords_asTheOwnerNamedThem();
    void animation_tab_hasTheAnimationSettingsAndAppliesThem();
    void preview_doublePage_showsAndWritesItsSettingsAboveTheReadingDirection();
    void preview_arrowKeys_underTheReadingDirectionWrittenAndRestored();
    void preview_arrowKeys_chineseNames_asTheOwnerNamedThem();
    void preview_directionPictures_followTheReadingAndPageTurnDirections();
    void preview_widePageRatio_besideTheWidePagesEditableOnlyWhenChecked();
    void preview_widePageRatio_chineseWords_asThePlanHasThem();
    void preview_widePageRatio_eachFontSize_twoSpacesAfterTheCheckBox();
    void preview_autoRotate_afterThePageTurnDirectionWrittenAndRestored();
    void preview_autoRotate_chineseNames_asTheOwnerNamedThem();
    void directionPicture_eachWay_fromThePageFirstToTheOther();
    void animation_doublePage_choosesHowTwoAnimationsSideBySidePlay();
    void preview_pageMemory_hasThreeGigabytes();
    void fileOperations_changes_areWrittenAndSignalled();
    void advanced_changes_areWrittenAndSignalled();
    void changes_eachSetting_loggedInTheWordsOfTheSettingsFile();
    void advanced_filenameEncoding_showsAndWritesTheSetting();
    void advanced_crashDump_isWrittenAndRestored();
    void advanced_searchLevels_isWrittenAndRestored();
    void advanced_searchHistoryClear_clearsWhenThereIsOne();
    void memory_estimate_followsTheSliders();
    void memory_mostOverTheComputersMemory_warns();
    void memory_newSliders_writeTheSettings();
    void performance_imageSizeLimit_lastInAGroupOfItsOwn();
    void performance_presets_fourWithTheirNotesTheValuesOneChecked();
    void performance_presetChosen_itsValuesShownAndAppliedTogether();
    void performance_valueChanged_showsThePresetOfTheValues();
    void performance_details_foldedUnlessCustomTheDialogAsTall();
    void performance_custom_opensTheDetails();
    void performance_detailsFoldedOrOpen_theOtherRowsStayInPlace();
    void performance_presets_rightAfterTheirLabel();
    void performance_detailsTitle_clickedOrItsKey_foldsAndOpens();
    void performance_presetsLabel_itsKeyGoesToTheCheckedWithoutChoosing();
    void performance_framesAtOnce_automaticByTheDecodingThreads();
    void performance_details_namedForWhatTheyDo();
    void page_rowGrows_everyRowAsTallAsItNeeds();
    void notes_cachesAndOverlay_sayWhatTheyAreFor();
    void notes_overlayKeyChangedOnItsTab_sayTheNewKey();
    void advanced_diagnostics_namedForWhatTheyDo();
    void notes_readingKeysChanged_sayTheNewKeys();
    void notes_arrowKeysChanged_sayTheFirstKeysOfTheirActions();
    void slider_dragging_appliesOnlyOnRelease();
    void slider_keyboard_appliesAtOnce();
    void slider_valueBetweenSteps_isShownUntilMoved();
    void slider_valueBetweenStepsDraggedAwayAndBack_showsTheSetting();
    void sliders_eachPage_lineUpAlsoAfterTheFontChanges();
    void performanceAndThumbnailSliders_lineUpWithTheFontSizeOfTheTheme();
    void slider_aloneOnItsPage_keepsItsWidthWhileDragged();
    void mnemonics_eachCategoryInEachLanguage_eachLetterOnce();
    void restoreAll_button_besideCloseWithoutALetter();
    void restoreAll_confirmed_everyTabAndTheShortcutsAtTheirDefaults();
    void restoreAll_cancelled_nothingChanges();
    void look_sidebarAndCloseRow_apartFromThePage();
    void look_linesAndListFrames_seenOnThePage();
    void look_groupTitles_largerTheirSettingsALittleIn();
    void form_rowWiderThanThePage_itsFieldUnderTheLabelFromItsText();
    void labels_withAMnemonic_giveTheirControlTheFocus();
    void labels_withAMnemonic_haveABuddy();
    void enterKey_inTheProgramsList_pressesNoButton();
    void restoreDefaults_eachTab_resetsOnlyItsSettings();
    void useTrash_off_disablesTheConfirmation();
    void deleteMethod_isALabelledRowAboveTheConfirmation();
    void language_other_showsTheRestartNote();
    void language_items_theSystemsFirstThenEachInItsOwnWords();
    void fontSize_firstItem_isTheSystemSize();
    void numberBoxes_numberTyped_appliedOnEnter();
    void typedFields_thenEscape_droppedAndLeftWithTheDialogOpen();
    void typedFields_thenTitleBarClose_dropped();
    void typedFields_thenCloseClicked_applied();
    void numberBoxes_firstItem_isTheSpecialValue();
    void numberBoxes_outOfRangeOrNotANumber_keepTheValue();
    void numberBoxes_clicked_selectTheTextToTypeOver();
    void numberBoxes_arrowKeysFromATypedValue_goToTheNearestInTheList();
    void numberBoxes_numberWithGroupSeparatorOrUnit_appliesTheWholeNumber();
    void numberBoxes_numberFollowedByMore_keepTheValue();
    void numberBoxes_pageKeysFromATypedValue_goToTheNearestInTheList();
    void numberBoxes_altDown_opensTheListWithoutChanging();
    void numberBoxes_downFromAboveTheList_keepsTheValue();
    void numberBoxes_draggedAcrossTheText_selectsWhatItWentOver();
    void reading_widthNote_saysTheRangeOfTheLimit();
    void filenameFontSize_changes_areWrittenAtOnce();
    void fontSize_note_saysItAppliesWhenClosed();
    void construct_withShortcuts_hasTheShortcutsCategoryBeforeTheMouse();
    void construct_categories_namesWholeInTheList();
    void construct_categories_aLineBeforePerformance();
    void categories_ctrlTabOrPageKeys_goToTheNextAndThePrevious();
    void categories_ctrlTabInARecordingKeyBox_recordedNotTheNextCategory();
    void dialog_largestFont_withinTheScreenThePagesWhole();
    void dialog_largeFont_withinTheScreenAndThePageScrolls();
    void dialog_roomOnTheScreen_noPageScrolls();
    void dialog_notesWrapBesideAScrollBar_noPageScrolls();
    void dialog_fitted_everyPageInTheInterfacesFont();
    void pages_tabFromTheCategories_goesToTheFirstSetting();
    void pages_tab_goesThroughEachSettingOnce();
    void pages_focusOnASettingOutOfView_scrollsToIt();
    void pages_wheelOverASetting_scrollsThePage();
    void groups_eachTab_theSettingsOfTable1InOrder();
    void groups_inChinese_theViewingPagesDisplayApartFromThePreviewModes();
    void checkBoxes_eachTab_inARowWithALabel();
    void dependents_eachTab_indentedUnderWhatTheyBelongTo();
    void dependents_largerFont_indentedAsFarAsTheCheckBoxText();
    void scrollAreas_qtsScrollBarsNeverShown();
    // In the program's style (ApplyTheme()), as those after the sliders'
    // (sliders_eachPage_lineUpAlsoAfterTheFontChanges() is without it).
    void page_roomForTheScrollBar_besideTheSettingsOnBothSides();
    void notes_eachTab_rightUnderTheirSettingWithoutRoomLeft();
    void notes_bothThemes_readableOnThePage();
    void restoreDefaults_general_keepsTheLanguage();
    void general_background_customChosenAgain_picksAColour();
    void general_background_keysOntoCustom_pickOnce();
    void memoryUsage_largerFont_itsPartsLarger();
    void thumbnails_sliders_valuesLinedUp();
    void thumbnails_namesHidden_theirFontSizeGreyed();
    void advanced_archiveNames_toldTheArchiveReopens();
    void labels_ofEachRow_levelWithTheirControl();
    void numberBoxes_besideASpinBox_theirTextsLevel();
    void numberBoxes_besideASpinBox_theirFramesLineUp();
    void numberBoxes_textOfAnyFont_whereALabelPutsIt();
    void spacing_largerFont_growsWithIt();
    void lists_windowDestroyedOnceClosed_openChooseAndCloseAgain();
    void shortcuts_list_hasTheActionsThatWorkNow();
    void shortcuts_showAll_theBasicActionsOrAllInOrder();
    void showShortcutsPage_withOrWithoutTheShortcuts_showsItsPageIfAny();
    void shortcuts_list_everyActionThatCanHaveAKey();
    void shortcuts_search_byTheNameOrTheKey();
    void shortcuts_searchHidesTheSelected_noneSelected();
    void shortcuts_searchThenKeysChange_listedByTheKeysNow();
    void shortcuts_severalKeys_listedAndFoundByEach();
    void shortcuts_tab_fromTheTopDown();
    void shortcuts_escapeInTheSearch_clearsItBeforeClosing();
    void shortcuts_exportThenImport_theSameShortcuts();
    void shortcuts_import_replacesAndSaysWhatWasLeftOut();
    void shortcuts_importArrays_saysWhatWasLeftOut();
    void shortcuts_importEarlierVersion_convertedAndSaysOnlyWhatWasLeftOut();
    void shortcuts_readingMode_listedWithItsKeys();
    void reading_tab_hasTheReadingSettingsAndAppliesThem();
    void shortcuts_columns_canBeResizedByHand();
    void shortcuts_folderKeys_globalForTheThreeModes();
    void shortcuts_recorded_isAppliedSavedAndSignalled();
    void shortcuts_recorded_keepsEntriesThisVersionDoesNotKnow();
    void shortcuts_conflict_isNotAppliedUntilReplaced();
    void shortcuts_conflictWithALaterMode_namesIt();
    void shortcuts_clearAndReset_removeAndRestore();
    void shortcuts_onlyAModifierPressed_keepsTheShortcut();
    void shortcuts_focusLeftAfterAModifier_keepsTheShortcut();
    void shortcuts_chordImported_keptWhenItsFieldIsLeft();
    void shortcuts_resetAll_restoresTheDefaults();
    void shortcuts_resetAllWithChanges_asksFirst();
    void shortcuts_resetAllWithoutChanges_asksNothing();
    void shortcuts_restoreAll_asksOnce();
    void shortcuts_clearWhileReplaceWaits_keepsTheKey();
    void shortcuts_escapeInAKeyBox_keepsTheKeysAndLeaves();
    void shortcuts_escapeWhileAKeyIsHeld_keepsTheKeys();
    void shortcuts_shiftTabInAKeyBox_leavesWithoutRecording();
    void shortcuts_chordImported_keptWhenItsFieldIsLeftByTab();
    void shortcuts_keyBoxes_tellHowToLeave();
    void shortcuts_keyBoxes_sayToPressAShortcut();
    void notes_fourthAnalysis_asTheDesign();
    void shortcuts_importOfManyIssues_toldInAFewLines();
    void shortcuts_namesLikeHtml_shownAsWritten();
    void shortcuts_exportedWithoutASuffix_getsJson();
    void shortcuts_shortDialog_scrollsAsAWhole();
    void shortcuts_keyBoxes_showTheKeysInOrder();
    void shortcuts_recordedInAnEmptyBox_addedAfterTheOthers();
    void shortcuts_recordedOverAKey_replacesOnlyIt();
    void shortcuts_recordedKeyTheActionHas_changesNothing();
    void shortcuts_clearOneBox_removesOnlyItsKey();
    void shortcuts_reset_restoresEveryDefaultKey();
    void shortcuts_conflictAndReset_replaceTakesOnlyThatKey();
    void shortcuts_conflictWaiting_anotherKeyRecorded_dropsIt();
    void shortcuts_exportThenImport_severalKeys_theSame();
    void shortcuts_keypadKey_recordedWithoutTheKeypad();
    void shortcuts_keypadEnter_recordedAsTheMainOne();
    void shortcuts_namesInChinese_aScreenAndALittleApart();
    void shortcuts_onlyAModifierInAnEmptyBox_addsNothing();
    void shortcuts_showAll_notPressedEachTimeTheDialogOpens();
    void shortcuts_showAll_namesFitTheColumnSizedBefore();
    void shortcuts_search_findsTheActionsListedOnlyWithShowAll();
    void shortcuts_keysChangedThenShowAll_theChangedOneStays();
    void shortcuts_readingMode_firstAndLastPageAsInTheMenus();
    void shortcuts_selected_namedWithItsGroup();
    void shortcuts_conflictWithAHiddenAction_namesItsGroupAndReplaces();
    void shortcuts_importTakesAKeyOfAHiddenAction_namesItsGroup();
    void mouse_tab_afterTheShortcutsWithTheModesSideBySide();
    void mouse_tab_oddOrEvenWidth_listsAsWide();
    void mouse_actionLists_noneThenTheModeThenEachGroupApart();
    void mouse_actionLists_keysAndWheelPassOverTheGroupNames();
    void mouse_actionLists_groupNamesBoldInTheListsFont();
    void mouse_changes_areWrittenAndSignalled();
    void mouse_clicksTurnPages_doubleClickGreyedOutWithItsNote();

private:
    // The row of an action on the shortcuts tab, by its name.
    static QTreeWidgetItem* ShortcutItem(const SettingsDialog& dialog, const QString& name)
    {
        const QList<QTreeWidgetItem*> found =
            Find<QTreeWidget>(dialog, "shortcutTree")
                ->findItems(name, Qt::MatchExactly | Qt::MatchRecursive);
        return found.isEmpty() ? nullptr : found.first();
    }
    // The row of an action in a group, by their names: the preview and the
    // reading mode have actions of the same names (M26.5).
    static QTreeWidgetItem* ShortcutItemIn(const SettingsDialog& dialog, const QString& group,
                                           const QString& name)
    {
        const QTreeWidget* tree = Find<QTreeWidget>(dialog, "shortcutTree");
        for (int i = 0; i < tree->topLevelItemCount(); ++i) {
            QTreeWidgetItem* each = tree->topLevelItem(i);
            for (int j = 0; each->text(0) == group && j < each->childCount(); ++j) {
                if (each->child(j)->text(0) == name) {
                    return each->child(j);
                }
            }
        }
        return nullptr;
    }
    // Selects an action as the user does: one listed only with Show All
    // after pressing it (M26.5).
    static void SelectShortcut(const SettingsDialog& dialog, QTreeWidgetItem* item)
    {
        QVERIFY(item != nullptr);
        if (item->isHidden() || item->parent()->isHidden()) {
            QPushButton* show_all = Find<QPushButton>(dialog, "shortcutShowAll");
            QVERIFY(show_all != nullptr && !show_all->isChecked());
            show_all->click();
        }
        QVERIFY(!item->isHidden() && !item->parent()->isHidden());
        Find<QTreeWidget>(dialog, "shortcutTree")->setCurrentItem(item);
    }
    static void SelectShortcut(const SettingsDialog& dialog, const QString& name)
    {
        SelectShortcut(dialog, ShortcutItem(dialog, name));
    }
    // The actions the shortcuts tab lists, as "Group: Action".
    static QStringList ShownShortcuts(const SettingsDialog& dialog)
    {
        const QTreeWidget* tree = Find<QTreeWidget>(dialog, "shortcutTree");
        QStringList names;
        for (int i = 0; i < tree->topLevelItemCount(); ++i) {
            const QTreeWidgetItem* group = tree->topLevelItem(i);
            for (int j = 0; !group->isHidden() && j < group->childCount(); ++j) {
                if (!group->child(j)->isHidden()) {
                    names << group->text(0) + u": " + group->child(j)->text(0);
                }
            }
        }
        return names;
    }
    // The key boxes of the shortcuts tab, 1 to 3, and their Clear (M26).
    static QKeySequenceEdit* KeyBox(const SettingsDialog& dialog, int box)
    {
        return Find<QKeySequenceEdit>(dialog,
                                      ("shortcutEdit" + QByteArray::number(box)).constData());
    }
    static QPushButton* ClearButton(const SettingsDialog& dialog, int box)
    {
        return Find<QPushButton>(dialog, ("shortcutClear" + QByteArray::number(box)).constData());
    }
    // What the three boxes show, as settings.json writes keys.
    static QStringList BoxKeys(const SettingsDialog& dialog)
    {
        QStringList keys;
        for (int box = 1; box <= 3; ++box) {
            keys << KeyBox(dialog, box)->keySequence().toString(QKeySequence::PortableText);
        }
        return keys;
    }
    // Records sequence in a box for the selected action, as pressing the keys
    // there does: a key pressed (not a modifier alone, M23), which ends with
    // sequence.
    static void Record(const SettingsDialog& dialog, const QKeySequence& sequence, int box = 1)
    {
        QKeySequenceEdit* edit = KeyBox(dialog, box);
        QKeyEvent press(QEvent::KeyPress, sequence[0].key(), sequence[0].keyboardModifiers());
        QApplication::sendEvent(edit, &press);
        edit->setKeySequence(sequence);
        emit edit->editingFinished();
    }
    static QString Native(const QKeySequence& sequence)
    {
        return sequence.toString(QKeySequence::NativeText);
    }

    // labels_ofEachRow_levelWithTheirControl() for a dialog shown.
    static void CheckLabelsLevelWithTheirControls(const SettingsDialog& dialog);

    // The form of the page widget is on (M15: in a scroll area).
    static QFormLayout* FormOf(const QWidget* widget)
    {
        for (const QWidget* each = widget; each != nullptr; each = each->parentWidget()) {
            if (each->objectName() == QLatin1String("settingsPageContent")) {
                return each->findChild<QFormLayout*>();
            }
        }
        return nullptr;
    }
    // The row of form widget is in: in its field, with what is under it, or
    // the field itself; -1 for none.
    static int FormRow(const QFormLayout* form, QWidget* widget)
    {
        for (QWidget* each = widget; each != nullptr; each = each->parentWidget()) {
            int row = -1;
            QFormLayout::ItemRole role{};
            form->getWidgetPosition(each, &row, &role);
            if (row >= 0) {
                return row;
            }
        }
        return -1;
    }
    // The text of the label of widget's row; empty for none. Also of a row
    // of its own that holds its label (the presets, M32-03): the label there
    // whose buddy is widget or holds it.
    static QString LabelOf(QWidget* widget)
    {
        const QFormLayout* form = FormOf(widget);
        if (form == nullptr) {
            return {};
        }
        const int row = FormRow(form, widget);
        const QLayoutItem* item = form->itemAt(row, QFormLayout::LabelRole);
        if (const auto* label = item != nullptr ? qobject_cast<QLabel*>(item->widget()) : nullptr) {
            return label->text();
        }
        const QLayoutItem* spanning = form->itemAt(row, QFormLayout::SpanningRole);
        if (spanning != nullptr && spanning->widget() != nullptr) {
            for (const QLabel* label : spanning->widget()->findChildren<QLabel*>()) {
                const QWidget* buddy = label->buddy();
                if (buddy != nullptr && (buddy == widget || buddy->isAncestorOf(widget))) {
                    return label->text();
                }
            }
        }
        return {};
    }
    // The title of the group widget is in (M15): the nearest above its row.
    static QString GroupOf(QWidget* widget)
    {
        const QFormLayout* form = FormOf(widget);
        if (form == nullptr) {
            return QStringLiteral("(no form)");
        }
        for (int row = FormRow(form, widget); row >= 0; --row) {
            const QLayoutItem* item = form->itemAt(row, QFormLayout::SpanningRole);
            if (item != nullptr && item->widget() != nullptr &&
                item->widget()->objectName() == QLatin1String("settingsSection")) {
                return item->widget()
                    ->findChild<QLabel*>(QStringLiteral("settingsSectionTitle"))
                    ->text();
            }
        }
        return QStringLiteral("(no group)");
    }
    // The groups of a tab's page, by their titles, in order.
    static QStringList Groups(const SettingsDialog& dialog, const QString& tab)
    {
        QStringList titles;
        const QWidget* page = CategoryPage(dialog, tab);
        const QFormLayout* form = page != nullptr ? page->findChild<QFormLayout*>() : nullptr;
        for (int row = 0; form != nullptr && row < form->rowCount(); ++row) {
            const QLayoutItem* item = form->itemAt(row, QFormLayout::SpanningRole);
            if (item != nullptr && item->widget() != nullptr &&
                item->widget()->objectName() == QLatin1String("settingsSection")) {
                titles << item->widget()
                              ->findChild<QLabel*>(QStringLiteral("settingsSectionTitle"))
                              ->text();
            }
        }
        return titles;
    }

    // The numbers typed or chosen (M16): each box, its setting, the text of
    // its first item, a value typed and its text, and texts it does not take.
    struct NumberBox {
        const char* name;
        int (Settings::*get)() const;
        QString special;
        int typed;
        QString typed_text;
        QStringList rejected;
    };
    static QList<NumberBox> NumberBoxes()
    {
        return {
            {"fontSizeCombo",
             &Settings::GetFontSize,
             QStringLiteral("Same as the System"),
             12,
             QStringLiteral("12 pt"),
             {QStringLiteral("99"), QStringLiteral("5"), QStringLiteral("a")}},
            {"filenameFontSizeCombo",
             &Settings::GetFilenameFontSize,
             QStringLiteral("Same as the Interface"),
             12,
             QStringLiteral("12 pt"),
             {QStringLiteral("99"), QStringLiteral("5"), QStringLiteral("a")}},
            {"readingMaxWidthCombo",
             &Settings::GetReadingMaxWidth,
             QStringLiteral("No limit"),
             1650,
             QStringLiteral("1650 pixels"),
             {QStringLiteral("30000"), QStringLiteral("-5"), QStringLiteral("a")}},
        };
    }
    // Types text over the whole text of a box, then Enter.
    static void TypeInto(QComboBox* combo, const QString& text)
    {
        QLineEdit* edit = combo->lineEdit();
        edit->selectAll();
        QTest::keyClicks(edit, text);
        QTest::keyClick(edit, Qt::Key_Return);
    }

    // The fields typed in (M23-01): the number boxes, the spin boxes, the
    // program. What is typed, the setting it is for, and that typed.
    struct TypedField {
        const char* name;
        QString typed;
        std::function<QVariant(const Settings&)> get;
        QVariant applied;
    };
    static QList<TypedField> TypedFields()
    {
        return {
            {"fontSizeCombo", QStringLiteral("13"),
             [](const Settings& settings) { return QVariant(settings.GetFontSize()); }, 13},
            {"filenameFontSizeCombo", QStringLiteral("13"),
             [](const Settings& settings) { return QVariant(settings.GetFilenameFontSize()); }, 13},
            {"readingMaxWidthCombo", QStringLiteral("1650"),
             [](const Settings& settings) { return QVariant(settings.GetReadingMaxWidth()); },
             1650},
            {"customScaleSpin", QStringLiteral("150"),
             [](const Settings& settings) { return QVariant(settings.GetPreviewCustomScale()); },
             150},
            {"readingWidthPercentSpin", QStringLiteral("70"),
             [](const Settings& settings) { return QVariant(settings.GetReadingWidthPercent()); },
             70},
            {"readingPageGapSpin", QStringLiteral("37"),
             [](const Settings& settings) { return QVariant(settings.GetReadingPageGap()); }, 37},
            {"widePageRatioSpin", QStringLiteral("1.3"),
             [](const Settings& settings) {
                 return QVariant(settings.GetDoublePageWidePageRatio());
             },
             1.3},  // M27
            // The external program's field a list since M30 (圖 3): chosen,
            // not typed.
        };
    }
    // Shows dialog on the tab of field, which gets the focus, and types text
    // over its whole text, without Enter.
    static void TypeOver(SettingsDialog& dialog, QWidget* field, const QString& text)
    {
        CategoryList* tabs = Categories(dialog);
        for (int i = 0; i < tabs->CategoryCount(); ++i) {
            if (Pages(dialog)->widget(i)->isAncestorOf(field)) {
                tabs->SetCurrentCategory(i);
            }
        }
        dialog.show();
        QVERIFY(QTest::qWaitForWindowActive(&dialog));
        field->setFocus();
        QVERIFY(field->hasFocus());
        QWidget* target = field;
        if (auto* combo = qobject_cast<QComboBox*>(field)) {
            target = combo->lineEdit();
            combo->lineEdit()->selectAll();
        } else if (auto* spin = qobject_cast<QAbstractSpinBox*>(field)) {
            spin->selectAll();
        } else if (auto* edit = qobject_cast<QLineEdit*>(field)) {
            edit->selectAll();
        }
        QTest::keyClicks(target, text);
    }
    // The text a field shows.
    static QString TextOf(const QWidget* field)
    {
        if (const auto* combo = qobject_cast<const QComboBox*>(field)) {
            return combo->currentText();
        }
        if (const auto* spin = qobject_cast<const QAbstractSpinBox*>(field)) {
            return spin->text();
        }
        if (const auto* edit = qobject_cast<const QLineEdit*>(field)) {
            return edit->text();
        }
        return {};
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
    // The label whose key gives widget the focus.
    static const QLabel* LabelFor(const SettingsDialog& dialog, const QWidget* widget)
    {
        for (const QLabel* label : dialog.findChildren<QLabel*>()) {
            if (label->buddy() == widget) {
                return label;
            }
        }
        return nullptr;
    }

    // The page of a tab, by its text.
    static QWidget* CategoryPage(const SettingsDialog& dialog, const QString& text)
    {
        const CategoryList* categories = Categories(dialog);
        for (int i = 0; categories != nullptr && i < categories->CategoryCount(); ++i) {
            if (categories->CategoryName(i) == text) {
                return Pages(dialog)->widget(i);
            }
        }
        return nullptr;
    }
    // The categories at the left and their pages (M32.5).
    static CategoryList* Categories(const SettingsDialog& dialog)
    {
        return Find<CategoryList>(dialog, "settingsCategories");
    }
    static QStackedWidget* Pages(const SettingsDialog& dialog)
    {
        return Find<QStackedWidget>(dialog, "settingsPages");
    }
    // The shortcuts tab's page; its message boxes answered Yes.
    static ShortcutsPage* ShortcutsPageOf(const SettingsDialog& dialog)
    {
        return dialog.findChild<ShortcutsPage*>();
    }
    static int AnswerYes(QMessageBox& /*box*/) { return QMessageBox::Yes; }

    // A note under a setting, or a caption of the memory page: marked since
    // M31.5 (R3-U04); before, only told by being shown disabled.
    static bool IsNote(const QLabel* label)
    {
        if (label->property("settingNote").toBool()) {
            return true;
        }
        if (label->isEnabled()) {
            return false;
        }
        for (const QWidget* parent = label; parent != nullptr; parent = parent->parentWidget()) {
            if (parent->objectName() == QLatin1String("memoryUsage")) {
                return true;  // its captions
            }
        }
        return label->wordWrap();
    }

    // The Performance page's details open (M32): their sliders shown.
    static void OpenDetails(const SettingsDialog& dialog)
    {
        auto* button = dialog.findChild<QToolButton*>(QStringLiteral("performanceDetailsButton"));
        if (button != nullptr && button->arrowType() != Qt::DownArrow) {
            button->click();
            // Laid out again, as the event loop would: the rows shown.
            QCoreApplication::sendPostedEvents(nullptr, QEvent::LayoutRequest);
        }
    }

    // The dialog shown on a tab: its page laid out.
    static void ShowCategory(SettingsDialog& dialog, const QString& text)
    {
        CategoryList* categories = Categories(dialog);
        QVERIFY(categories != nullptr);
        bool found = false;
        for (int i = 0; i < categories->CategoryCount(); ++i) {
            if (categories->CategoryName(i) == text) {
                categories->SetCurrentCategory(i);
                found = true;
            }
        }
        QVERIFY2(found, qPrintable(text));
        dialog.show();
        QVERIFY(QTest::qWaitForWindowExposed(&dialog));
    }

    template <typename T>
    static T* Find(const SettingsDialog& dialog, const char* name)
    {
        T* widget = dialog.findChild<T*>(QLatin1String(name));
        if (widget == nullptr) {
            qWarning("no widget %s", name);
        }
        return widget;
    }
    // Picks the item of a combo box with data.
    static void Choose(QComboBox* combo, const QVariant& data)
    {
        combo->setCurrentIndex(combo->findData(data));
    }
    // The colour the swatch of the pages' background shows (M27), in its
    // middle, as #rrggbb.
    static QString SwatchColour(QWidget& swatch)
    {
        const QImage image = swatch.grab().toImage();
        return image.pixelColor(image.width() / 2, image.height() / 2).name();
    }
    // A mouse input's action in settings as its list keeps it (M26): -1 for
    // none, or the right button's context menu.
    static int MouseActionData(const Settings& settings, KeyContext mode, MouseInput input)
    {
        const std::optional<KeyAction> action = settings.GetMouseAction(mode, input);
        return action.has_value() ? static_cast<int>(*action) : -1;
    }
    // The action lists of the mouse's tab (M26, 圖 2), with what each is for.
    struct MouseList {
        const char* name;
        KeyContext mode;
        MouseInput input;
    };
    static QList<MouseList> MouseLists()
    {
        return {
            {"previewDoubleClickCombo", KeyContext::PreviewMode, MouseInput::DoubleClick},
            {"readingDoubleClickCombo", KeyContext::ReadingMode, MouseInput::DoubleClick},
            {"previewMiddleClickCombo", KeyContext::PreviewMode, MouseInput::MiddleClick},
            {"readingMiddleClickCombo", KeyContext::ReadingMode, MouseInput::MiddleClick},
            {"previewRightClickCombo", KeyContext::PreviewMode, MouseInput::RightClick},
            {"readingRightClickCombo", KeyContext::ReadingMode, MouseInput::RightClick},
            {"previewBackButtonCombo", KeyContext::PreviewMode, MouseInput::BackButton},
            {"readingBackButtonCombo", KeyContext::ReadingMode, MouseInput::BackButton},
            {"previewForwardButtonCombo", KeyContext::PreviewMode, MouseInput::ForwardButton},
            {"readingForwardButtonCombo", KeyContext::ReadingMode, MouseInput::ForwardButton},
        };
    }

    std::unique_ptr<QTemporaryDir> dir_;
    std::unique_ptr<Settings> settings_;
    std::unique_ptr<KeyboardShortcutManager> shortcuts_;
};

void TestSettingsDialog::init()
{
    dir_ = std::make_unique<QTemporaryDir>();
    QVERIFY(dir_->isValid());
    settings_ = std::make_unique<Settings>(dir_->filePath(QStringLiteral("settings.json")));
    settings_->Load();
    shortcuts_ = std::make_unique<KeyboardShortcutManager>();
    // The tests' system speaks Traditional Chinese, whatever the machine's
    // (a new settings file's language is the system's, M33).
    SetSystemLanguagesForTesting(QStringList{QStringLiteral("zh-TW")});
}

void TestSettingsDialog::construct_withShortcuts_hasTheShortcutsCategoryBeforeTheMouse()
{
    // The mouse's after the shortcuts' (M26, 待確認問題 2), M its letter
    // (實作時的決定 29). Since M32.5 (docs/milestones/
    // M32.5-interface-structure.md, 實作時的決定 1): what the preview and the
    // reading modes share (General's) with the animations' after the
    // thumbnail mode's, the files and archives, Performance and the
    // diagnostics below the line.
    SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"), shortcuts_.get());
    const CategoryList* tabs = Categories(dialog);
    QVERIFY(tabs != nullptr);
    QStringList names;
    for (int i = 0; i < tabs->CategoryCount(); ++i) {
        names << tabs->CategoryName(i);
    }
    QCOMPARE(names,
             (QStringList{QStringLiteral("&General"), QStringLiteral("&Thumbnail Mode"),
                          QStringLiteral("&Viewing"), QStringLiteral("&Preview Mode"),
                          QStringLiteral("&Reading Mode"), QStringLiteral("&Files and Archives"),
                          QStringLiteral("&Keyboard Shortcuts"), QStringLiteral("&Mouse"),
                          QStringLiteral("Performa&nce"), QStringLiteral("&Diagnostics")}));
}

void TestSettingsDialog::construct_categories_namesWholeInTheList()
{
    // The categories in a list at the left (docs/milestones/
    // M32.5-interface-structure.md, 實作時的決定 1): as wide as its names,
    // each whole, also at the largest fonts (the tabs were each in view
    // since M7, M18.5-07).
    for (const int font_size : {0, 32}) {
        ApplyFontSize(font_size);
        const auto restore = qScopeGuard([] { ApplyFontSize(0); });
        SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"), shortcuts_.get());
        dialog.show();
        QVERIFY(QTest::qWaitForWindowExposed(&dialog));
        CategoryList* categories = Categories(dialog);
        QVERIFY(categories != nullptr);
        QTRY_VERIFY(categories->width() >= categories->sizeHint().width());
        for (int i = 0; i < categories->CategoryCount(); ++i) {
            QString name = categories->CategoryName(i);
            name.remove(QLatin1Char('&'));
            QVERIFY2(
                categories->fontMetrics().horizontalAdvance(name) < categories->viewport()->width(),
                qPrintable(QStringLiteral("%1 at %2").arg(name).arg(font_size)));
        }
    }
}

void TestSettingsDialog::construct_categories_aLineBeforePerformance()
{
    // The settings few change below a line (實作時的決定 1): a row of the
    // list that is no category, right before Performance.
    SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"), shortcuts_.get());
    const CategoryList* categories = Categories(dialog);
    QVERIFY(categories != nullptr);
    QCOMPARE(categories->count(), categories->CategoryCount() + 1);
    int line = -1;
    for (int row = 0; row < categories->count(); ++row) {
        if (categories->item(row)->text().isEmpty()) {
            line = row;
        }
    }
    QVERIFY(line > 0);
    QCOMPARE(categories->item(line - 1)->text(), QStringLiteral("&Mouse"));
    QCOMPARE(categories->item(line + 1)->text(), QStringLiteral("Performa&nce"));
    QVERIFY(!categories->item(line)->flags().testFlag(Qt::ItemIsSelectable));
}

void TestSettingsDialog::categories_ctrlTabOrPageKeys_goToTheNextAndThePrevious()
{
    // As QTabWidget's keys for its tabs: from a setting too, round at the
    // ends.
    SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"), shortcuts_.get());
    ShowCategory(dialog, QStringLiteral("&General"));
    CategoryList* categories = Categories(dialog);
    QVERIFY(categories != nullptr);
    QWidget* language = Find<QComboBox>(dialog, "languageCombo");
    QVERIFY(language != nullptr);
    language->setFocus();
    QTest::keyClick(language, Qt::Key_Tab, Qt::ControlModifier);
    QCOMPARE(categories->CurrentCategory(), 1);
    QCOMPARE(Pages(dialog)->currentIndex(), 1);
    QTest::keyClick(dialog.focusWidget(), Qt::Key_Backtab, Qt::ControlModifier | Qt::ShiftModifier);
    QCOMPARE(categories->CurrentCategory(), 0);
    // From the list (a box of choices takes PgUp and PgDown itself, as with
    // the tabs): it leaves them to the dialog.
    categories->setFocus();
    QTest::keyClick(categories, Qt::Key_PageUp, Qt::ControlModifier);
    QCOMPARE(categories->CurrentCategory(), categories->CategoryCount() - 1);
    QTest::keyClick(categories, Qt::Key_PageDown, Qt::ControlModifier);
    QCOMPARE(categories->CurrentCategory(), 0);
}

void TestSettingsDialog::categories_ctrlTabInARecordingKeyBox_recordedNotTheNextCategory()
{
    // What takes the keys has them first: a key box of the shortcuts' page
    // records Ctrl+Tab, as with the tabs (their keys came after the box's).
    SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"), shortcuts_.get());
    ShowCategory(dialog, QStringLiteral("&Keyboard Shortcuts"));
    CategoryList* categories = Categories(dialog);
    QVERIFY(categories != nullptr);
    const int shown = categories->CurrentCategory();
    SelectShortcut(dialog, QStringLiteral("Refresh"));
    QKeySequenceEdit* box = KeyBox(dialog, 2);  // empty: recording what is pressed
    QVERIFY(box != nullptr);
    box->setFocus();
    QTest::keyClick(box, Qt::Key_Tab, Qt::ControlModifier);
    QCOMPARE(categories->CurrentCategory(), shown);
}

void TestSettingsDialog::dialog_largestFont_withinTheScreenThePagesWhole()
{
    // Within the screen at the largest fonts (M18.5-07: the tabs went behind
    // arrows then), or as narrow as the list and the pages let it be; no page
    // cut off (its settings wrap), and Tab still goes from the categories to
    // the page's first setting (M15). The fonts of the tests are large boxes.
    ApplyTheme(ThemePreference::Dark);  // the program's style: its scroll bars over the pages
    ApplyFontSize(32);
    const auto restore = qScopeGuard([] { ApplyFontSize(0); });
    SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"), shortcuts_.get());
    ShowCategory(dialog, QStringLiteral("&General"));
    const QRect available = dialog.screen()->availableGeometry();
    QVERIFY2(dialog.frameGeometry().width() <= available.width() ||
                 dialog.width() == dialog.minimumSizeHint().width(),
             qPrintable(QStringLiteral("%1, at least %2")
                            .arg(dialog.frameGeometry().width())
                            .arg(dialog.minimumSizeHint().width())));
    CategoryList* categories = Categories(dialog);
    QVERIFY(categories != nullptr);
    for (int i = 0; i < categories->CategoryCount(); ++i) {
        categories->SetCurrentCategory(i);
        if (const auto* scroll = Pages(dialog)->widget(i)->findChild<QScrollArea*>()) {
            QTRY_VERIFY2(scroll->widget()->width() <= scroll->viewport()->width(),
                         qPrintable(categories->CategoryName(i)));  // not cut off
        }
    }
    categories->SetCurrentCategory(0);
    categories->setFocus();
    QTest::keyClick(categories, Qt::Key_Tab);
    QCOMPARE(dialog.focusWidget(), Find<QComboBox>(dialog, "languageCombo"));
}

void TestSettingsDialog::dialog_largeFont_withinTheScreenAndThePageScrolls()
{
    // M15 (待處理清單 M12-R4): as tall as the tallest page, but within the
    // screen; a page taller than that scrolls to its last setting, with its
    // "Restore Defaults" in view all the while.
    ApplyFontSize(32);
    const auto restore = qScopeGuard([] { ApplyFontSize(0); });
    SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"), shortcuts_.get());
    // The viewing page, the tallest since M32.5 (Advanced before).
    ShowCategory(dialog, QStringLiteral("&Viewing"));
    const QRect available = dialog.screen()->availableGeometry();
    QVERIFY2(dialog.frameGeometry().height() <= available.height(),
             qPrintable(QStringLiteral("%1 > %2")
                            .arg(dialog.frameGeometry().height())
                            .arg(available.height())));
    QWidget* page = CategoryPage(dialog, QStringLiteral("&Viewing"));
    QVERIFY(page != nullptr);
    auto* scroll = page->findChild<QScrollArea*>();
    QVERIFY(scroll != nullptr);
    QScrollBar* bar = scroll->verticalScrollBar();
    QTRY_VERIFY(bar->maximum() > 0);
    bar->setValue(bar->maximum());
    const QWidget* last = Find<QComboBox>(dialog, "animationDoublePageCombo");
    const QRect shown = scroll->viewport()->rect();
    QVERIFY(shown.contains(QRect(last->mapTo(scroll->viewport(), QPoint(0, 0)), last->size())));
    const QPushButton* restore_button = Find<QPushButton>(dialog, "viewingDefaults");
    QVERIFY(restore_button != nullptr);
    QVERIFY(!scroll->isAncestorOf(restore_button));
    QVERIFY(restore_button->isVisible());
}

void TestSettingsDialog::dialog_roomOnTheScreen_noPageScrolls()
{
    // With room on the screen, the dialog is as tall as its tallest page: no
    // page scrolls, its notes wrapped at the width it has. A tiny font, so
    // that the screen of the tests has the room: its fonts are large boxes,
    // and what is tested is the fitting, not the text.
    ApplyFontSize(4);
    const auto restore = qScopeGuard([] { ApplyFontSize(0); });
    SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"), shortcuts_.get());
    ShowCategory(dialog, QStringLiteral("&General"));
    // Not as tall as the screen allows (its height less a title bar).
    QVERIFY(dialog.height() +
                dialog.style()->pixelMetric(QStyle::PM_TitleBarHeight, nullptr, &dialog) <
            dialog.screen()->availableGeometry().height());
    CategoryList* tabs = Categories(dialog);
    for (int i = 0; i < tabs->CategoryCount(); ++i) {
        tabs->SetCurrentCategory(i);
        const auto* scroll = Pages(dialog)->widget(i)->findChild<QScrollArea*>();
        if (scroll == nullptr) {
            continue;  // the shortcuts' list scrolls itself
        }
        QTRY_COMPARE(scroll->viewport()->width(),
                     Pages(dialog)->widget(0)->findChild<QScrollArea*>()->viewport()->width());
        QVERIFY2(scroll->verticalScrollBar()->maximum() == 0, qPrintable(tabs->CategoryName(i)));
    }
}

void TestSettingsDialog::dialog_notesWrapBesideAScrollBar_noPageScrolls()
{
    // The dialog is fitted when first shown, before most of its pages are
    // laid out; a page's scroll bar is on until it is, and Qt keeps it while
    // the page does not fit beside it. Beside it, the notes wrap to more
    // lines: fitted to the page's whole width, the tallest page kept its
    // scroll bar (M15: the advanced settings at 8 points on Windows).
    ApplyFontSize(4);
    const auto restore = qScopeGuard([] { ApplyFontSize(0); });
    int page_width = 0;
    {
        SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"), shortcuts_.get());
        ShowCategory(dialog, QStringLiteral("&General"));
        page_width = CategoryPage(dialog, QStringLiteral("&General"))
                         ->findChild<QScrollArea*>()
                         ->viewport()
                         ->width();
    }
    SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"), shortcuts_.get());
    CategoryList* tabs = Categories(dialog);
    for (int i = 0; i < tabs->CategoryCount(); ++i) {
        if (const auto* scroll = Pages(dialog)->widget(i)->findChild<QScrollArea*>()) {
            auto* layout = qobject_cast<QBoxLayout*>(scroll->widget()->layout());
            QVERIFY(layout != nullptr);
            layout->insertWidget(0, new NoteAsWideAsThePage(page_width));
        }
    }
    ShowCategory(dialog, QStringLiteral("&General"));
    for (int i = 0; i < tabs->CategoryCount(); ++i) {
        tabs->SetCurrentCategory(i);
        const auto* scroll = Pages(dialog)->widget(i)->findChild<QScrollArea*>();
        if (scroll == nullptr) {
            continue;  // the shortcuts' list scrolls itself
        }
        QTRY_VERIFY2(scroll->viewport()->width() == page_width, qPrintable(tabs->CategoryName(i)));
        QVERIFY2(scroll->verticalScrollBar()->maximum() == 0, qPrintable(tabs->CategoryName(i)));
    }
}

void TestSettingsDialog::dialog_fitted_everyPageInTheInterfacesFont()
{
    // The interface's font comes with the style sheet when a control is
    // polished, which those of a page never shown were not yet when the
    // dialog was fitted (polished by the events after): the pages were
    // measured in the system's font, and with a larger one, the tallest kept
    // a scroll bar (M15: 12 points on Windows, its system's 9). As fitted,
    // before those events. The groups' titles a quarter larger, by the style
    // sheet as well (docs/milestones/M32.5-interface-structure.md, M32.5-02).
    QVERIFY(QApplication::font().pointSize() != 4);
    ApplyFontSize(4);
    const auto restore = qScopeGuard([] { ApplyFontSize(0); });
    SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"), shortcuts_.get());
    dialog.show();
    for (const QWidget* content :
         dialog.findChildren<QWidget*>(QStringLiteral("settingsPageContent"))) {
        for (const QWidget* widget : content->findChildren<QWidget*>()) {
            if (widget->window() == &dialog) {
                const bool title = widget->objectName() == QLatin1String("settingsSectionTitle");
                QVERIFY2(widget->font().pointSizeF() == (title ? 5.0 : 4.0),
                         qPrintable(QStringLiteral("%1 %2").arg(
                             QString::fromLatin1(widget->metaObject()->className()),
                             widget->objectName())));
            }
        }
    }
    QVERIFY(QTest::qWaitForWindowExposed(&dialog));
}

void TestSettingsDialog::pages_tabFromTheCategories_goesToTheFirstSetting()
{
    // A page's scroll area (M15) takes no focus: Tab from the categories
    // goes to the page's first setting, not to the area, which shows no focus.
    SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"), shortcuts_.get());
    ShowCategory(dialog, QStringLiteral("&General"));
    CategoryList* bar = Categories(dialog);
    bar->setFocus();
    QTest::keyClick(bar, Qt::Key_Tab);
    QCOMPARE(dialog.focusWidget(), Find<QComboBox>(dialog, "languageCombo"));
}

void TestSettingsDialog::pages_tab_goesThroughEachSettingOnce()
{
    // Tab goes through the settings of a page, each once, and on to
    // "Restore Defaults": not round the parts of a row (the preview's
    // display mode and its custom scale did, since M14).
    settings_->SetPreviewDisplayMode(DisplayMode::CustomScale);  // the scale too
    SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"), shortcuts_.get());
    ShowCategory(dialog, QStringLiteral("&General"));
    CategoryList* tabs = Categories(dialog);
    for (int i = 0; i < tabs->CategoryCount(); ++i) {
        tabs->SetCurrentCategory(i);
        QWidget* page = Pages(dialog)->widget(i);
        const auto* scroll = page->findChild<QScrollArea*>();
        if (scroll == nullptr ||
            page == CategoryPage(dialog, QStringLiteral("&Keyboard Shortcuts"))) {
            continue;  // the shortcuts: in their own order, with no Restore Defaults
        }
        tabs->setFocus();
        QList<QWidget*> passed;
        QWidget* focus = nullptr;
        for (int step = 0; step < 50; ++step) {
            QTest::keyClick(dialog.focusWidget(), Qt::Key_Tab);
            focus = dialog.focusWidget();
            if (!scroll->widget()->isAncestorOf(focus)) {
                break;
            }
            QVERIFY2(!passed.contains(focus), qPrintable(QStringLiteral("%1: %2").arg(
                                                  tabs->CategoryName(i), focus->objectName())));
            passed << focus;
        }
        QVERIFY2(qobject_cast<QPushButton*>(focus) != nullptr && page->isAncestorOf(focus),
                 qPrintable(tabs->CategoryName(i)));
        QVERIFY(!passed.isEmpty());
    }
}

void TestSettingsDialog::pages_focusOnASettingOutOfView_scrollsToIt()
{
    // A key that gives a setting out of view the focus scrolls it into view,
    // as Tab within the page does: its label's letter, Shift+Tab from
    // "Restore Defaults" (M15: a page scrolls on a screen not tall enough).
    ApplyFontSize(32);
    const auto restore = qScopeGuard([] { ApplyFontSize(0); });
    SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"), shortcuts_.get());
    // The viewing page, the tallest since M32.5 (Advanced's before).
    ShowCategory(dialog, QStringLiteral("&Viewing"));
    dialog.activateWindow();
    QVERIFY(QTest::qWaitForWindowActive(&dialog));
    const QWidget* page = CategoryPage(dialog, QStringLiteral("&Viewing"));
    QVERIFY(page != nullptr);
    auto* scroll = page->findChild<QScrollArea*>();
    QScrollBar* bar = scroll->verticalScrollBar();
    QTRY_VERIFY(bar->maximum() > 0);
    const auto in_view = [scroll](const QWidget* widget) {
        return scroll->viewport()->rect().contains(
            QRect(widget->mapTo(scroll->viewport(), QPoint(0, 0)), widget->size()));
    };

    bar->setValue(0);
    auto* restore_button = Find<QPushButton>(dialog, "viewingDefaults");
    QVERIFY(restore_button != nullptr);
    restore_button->setFocus();
    QTest::keyClick(restore_button, Qt::Key_Backtab);
    const QWidget* last = Find<QComboBox>(dialog, "animationDoublePageCombo");
    QCOMPARE(QApplication::focusWidget(), last);
    QVERIFY(in_view(last));

    bar->setValue(0);
    QWidget* speed = Find<QComboBox>(dialog, "animationSpeedCombo");  // far down the page
    QVERIFY(!in_view(speed));
#ifdef Q_OS_APPLE
    // No letters there (Qt gives none on Apple's platforms, M19 CI): the
    // focus as one would give it.
    speed->setFocus(Qt::ShortcutFocusReason);
#else
    const QLabel* label = LabelFor(dialog, speed);
    QVERIFY(label != nullptr);
    QTest::keyClick(&dialog, Qt::Key(MnemonicOf(label->text()).unicode()), Qt::AltModifier);
#endif
    QCOMPARE(QApplication::focusWidget(), speed);
    QVERIFY(in_view(speed));
}

void TestSettingsDialog::pages_wheelOverASetting_scrollsThePage()
{
    // The wheel scrolls a page (M15: a page scrolls on a screen not tall
    // enough): a list or a slider passing under the pointer is kept as it
    // is, not changed and saved. One given the focus, clicked or with Tab,
    // takes the wheel.
    ApplyFontSize(32);
    const auto restore = qScopeGuard([] { ApplyFontSize(0); });
    SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"), shortcuts_.get());
    // General: a list and a slider on a page that scrolls (Advanced's log
    // list and log files until M32.5, the diagnostics' page too short now).
    ShowCategory(dialog, QStringLiteral("&General"));
    dialog.activateWindow();
    QVERIFY(QTest::qWaitForWindowActive(&dialog));
    const QWidget* page = CategoryPage(dialog, QStringLiteral("&General"));
    QVERIFY(page != nullptr);
    QScrollBar* bar = page->findChild<QScrollArea*>()->verticalScrollBar();
    QTRY_VERIFY(bar->maximum() > 0);
    // As from the system: on to the parents while not taken.
    const auto wheel = [](QWidget* widget, int delta) {
        const QPointF at(widget->width() / 2.0, widget->height() / 2.0);
        QWheelEvent event(at, widget->mapToGlobal(at), QPoint(), QPoint(0, delta), Qt::NoButton,
                          Qt::NoModifier, Qt::NoScrollPhase, false);
        QSpontaneKeyEvent::setSpontaneous(&event);
        QCoreApplication::instance()->notify(widget, &event);
    };
    QSignalSpy changed(&dialog, &SettingsDialog::SettingsChanged);
    auto* list = Find<QComboBox>(dialog, "openFolderModeCombo");
    auto* slider = Find<QSlider>(dialog, "readingHistoryLimitSlider");
    for (QWidget* setting : std::initializer_list<QWidget*>{list, slider}) {
        bar->setValue(bar->maximum());  // the page's end
        wheel(setting, 120);            // up
        QVERIFY2(bar->value() < bar->maximum(), qPrintable(setting->objectName()));
        QVERIFY(!setting->hasFocus());
    }
    QCOMPARE(changed.count(), 0);

    list->setFocus(Qt::MouseFocusReason);
    const int index = list->currentIndex();
    wheel(list, index + 1 < list->count() ? -120 : 120);
    QVERIFY(list->currentIndex() != index);
    QCOMPARE(changed.count(), 1);
}

void TestSettingsDialog::groups_eachTab_theSettingsOfTable1InOrder()
{
    // docs/milestones/M15-shortcuts-and-settings.md, 表 1: each page in
    // groups, each setting in its group, in the order of the table.
    struct Group {
        QString title;
        QList<const char*> names;
    };
    // Since M32.5 (docs/milestones/M32.5-interface-structure.md, 實作時的決定
    // 1, the owner's mock-up): what the preview and the reading modes share
    // (General's) and the animations' on the viewing page, the hidden items
    // (General's) and the search (Advanced's) with the thumbnail mode's, the
    // names in archives (Advanced's) with the files', the diagnostics on a
    // page of their own.
    QList<std::pair<QString, QList<Group>>> tabs
    {
        {QStringLiteral("&General"),
         {{QStringLiteral("Interface"), {"languageCombo", "themeCombo", "fontSizeCombo"}},
          {QStringLiteral("Opening"),
           {"startupCombo",  // M30, first
            "openFolderModeCombo", "openImageModeCombo", "readingHistoryLimitSlider"}}}},  // M30
            {QStringLiteral("&Thumbnail Mode"),
             {{QStringLiteral("Thumbnails"),
               {"thumbnailSizeSlider", "showFilenamesCheck", "filenameFontSizeCombo"}},
              {QStringLiteral("Listing"), {"showHiddenItemsCheck"}},
              {QStringLiteral("Search"), {"searchLevelsSlider", "clearSearchHistoryButton"}}}},
            // M28-01: the layout's bars first.
            {QStringLiteral("&Viewing"),
             {{QStringLiteral("Display"),
               {"layoutTopBarCheck", "layoutBottomBarCheck", "interpolationCombo",
                "shrinkOnlyCheck", "backgroundCombo"}},
              {QStringLiteral("Turning Pages"),
               {"atLastPageCombo", "previousFolderPageCombo", "sliderThumbnailsCheck"}},
              {QStringLiteral("Animation"),
               {"animationAutoplayCheck", "animationLoopCheck", "animationTooSlowCombo",
                "animationSpeedCombo"}},
              // The frames at once on the Performance page since M32.
              {QStringLiteral("Animation in Double Page"), {"animationDoublePageCombo"}}}},
            {QStringLiteral("&Preview Mode"),
             {{QStringLiteral("Display"),
               {"displayModeCombo", "customScaleSpin", "doublePageCheck", "firstPageSingleCheck",
                "widePageSingleCheck", "widePageRatioSpin", "readingDirectionCombo",
                "arrowKeysCombo", "autoRotateCombo"}}}},
            // The mouse's group on the mouse's own tab since M26, the control
            // bars' on General's layout since M28.
            {QStringLiteral("&Reading Mode"),
             {{QStringLiteral("Page Width"),
               {"readingWidthModeCombo", "readingWidthPercentSpin", "readingMaxWidthCombo"}},
              // Spacing: Layout is the viewing page's (R4-U80, M33).
              {QStringLiteral("Spacing and Scrolling"),
               {"readingPageGapSpin", "readingSmoothScrollingCheck"}}}},
            {QStringLiteral("&Files and Archives"),
             {{QStringLiteral("Deleting"), {"deleteMethodCombo", "confirmTrashCheck"}},
              {QStringLiteral("External Programs"), {"externalProgramsList"}},  // M30: a list
              {QStringLiteral("Archives"), {"detectEncodingCheck", "filenameEncodingCombo"}}}},
            // The memory on its own tab since M18.5-03; the Performance page
            // since M32 (docs/milestones/M32-performance-settings.md, 實作時的
            // 決定 1): the presets, the settings they set in the details (the
            // threads of Advanced, the frames at once of Animation), the image
            // size limit, no preset's, last.
            {QStringLiteral("Performa&nce"),
             {{QStringLiteral("Performance"),  // M32-02: Preset in the first delivery
               {"presetSaveMemoryRadio", "presetStandardRadio", "presetHighPerformanceRadio",
                "presetCustomRadio"}},
              {QStringLiteral("Detai&ls"),
               {"thumbnailMemorySlider", "pageMemorySlider", "archiveMemorySlider",
                "decodeMemorySlider", "preloadPagesSlider", "readThreadsSlider",
                "decodeThreadsSlider", "framesAtOnceSlider"}},
              {QStringLiteral("Images"), {"maxMegapixelsSlider"}}}},
            {QStringLiteral("&Diagnostics"),
             {{QStringLiteral("Diagnostics"),
#ifdef Q_OS_WIN
               {"logLevelCombo", "maxLogFilesSlider", "crashDumpCheck", "debugOverlayCheck"}}}},
#else
               {"logLevelCombo", "maxLogFilesSlider", "debugOverlayCheck"}}}},
#endif
    };
    SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"));
    for (const auto& [tab, groups] : tabs) {
        QStringList titles;
        for (const Group& group : groups) {
            titles << group.title;
        }
        QCOMPARE(Groups(dialog, tab), titles);
        ShowCategory(dialog, tab);
        OpenDetails(dialog);
        const QWidget* content =
            CategoryPage(dialog, tab)->findChild<QWidget*>(QStringLiteral("settingsPageContent"));
        int above = -1;  // the top of the setting before
        for (const Group& group : groups) {
            for (const char* name : group.names) {
                QWidget* widget = Find<QWidget>(dialog, name);
                QVERIFY2(widget != nullptr, name);
                QVERIFY2(CategoryPage(dialog, tab)->isAncestorOf(widget), name);
                QCOMPARE(GroupOf(widget), group.title);
                // Not wholly above it: in a row below, or beside it in its
                // row. A row's widgets are centred: one taller than the one
                // before starts higher (the custom scale beside the display
                // mode with macOS's fonts, M19 CI).
                QTRY_VERIFY2(widget->mapTo(content, QPoint(0, widget->height() - 1)).y() >= above,
                             name);
                above = widget->mapTo(content, QPoint()).y();
            }
        }
    }
}

void TestSettingsDialog::groups_inChinese_theViewingPagesDisplayApartFromThePreviewModes()
{
    // Display names the first group of the viewing page and the preview
    // mode's in English (docs/milestones/M32.5-interface-structure.md, 實作時
    // 的決定 1, the owner's mock-up); in Chinese the viewing page's is 畫面,
    // the preview mode's 顯示 as before.
    QTranslator translator;
    QVERIFY(translator.load(QStringLiteral(":/i18n/tsuzuku_zh_TW.qm")));
    QCoreApplication::installTranslator(&translator);
    const auto uninstall =
        qScopeGuard([&translator] { QCoreApplication::removeTranslator(&translator); });
    SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"));
    QCOMPARE(Groups(dialog, QStringLiteral("看圖(&V)")),
             (QStringList{QStringLiteral("畫面"), QStringLiteral("翻頁"), QStringLiteral("動畫"),
                          QStringLiteral("雙頁時的動畫")}));
    QCOMPARE(Groups(dialog, QStringLiteral("預覽模式(&P)")), QStringList{QStringLiteral("顯示")});
}

void TestSettingsDialog::checkBoxes_eachTab_inARowWithALabel()
{
    // M15 (負責人提出): no check box without a label between the lists, where
    // it looked like a part of the setting above it, or went unseen. The
    // label says what it is for.
    SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"));
    const QList<QCheckBox*> boxes = dialog.findChildren<QCheckBox*>();
    // 12 on Windows, with the crash dump's; the preview mode's click a list
    // on the mouse's tab since M26, the control bars' four lists on General
    // since M28.
    QVERIFY(boxes.size() >= 11);
    for (QCheckBox* box : boxes) {
        QVERIFY2(!LabelOf(box).isEmpty(), qPrintable(box->objectName()));
    }
}

void TestSettingsDialog::dependents_eachTab_indentedUnderWhatTheyBelongTo()
{
    // M15: indented under the setting they are of use with, as far as a
    // check box's text; the others in a row as far in as the lists.
    SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"));
    const auto left = [&dialog](const char* name) {
        return Find<QWidget>(dialog, name)->mapTo(&dialog, QPoint()).x();
    };
    ShowCategory(dialog, QStringLiteral("&Preview Mode"));
    // As wide as it would be (offscreen's screen is narrower: rows that do
    // not fit wrap, M32.5-03).
    dialog.resize(dialog.sizeHint().width(), dialog.height());
    QTRY_VERIFY(left("firstPageSingleCheck") > left("doublePageCheck"));
    QCOMPARE(left("widePageSingleCheck"), left("firstPageSingleCheck"));
    QCOMPARE(left("doublePageCheck"), left("displayModeCombo"));  // with the lists
    ShowCategory(dialog, QStringLiteral("&Files and Archives"));
    QTRY_VERIFY(left("confirmTrashCheck") > left("deleteMethodCombo"));
    ShowCategory(dialog, QStringLiteral("&Thumbnail Mode"));
    QTRY_VERIFY(left("filenameFontSizeRow") > left("showFilenamesCheck"));
}

void TestSettingsDialog::scrollAreas_qtsScrollBarsNeverShown()
{
    // docs/milestones/M30-startup-history.md, M30-05: the pages, the
    // shortcuts, the external programs: their scroll bars drawn over them
    // (the program's style), Qt's off.
    ApplyTheme(ThemePreference::Dark);  // the program's style
    ApplyFontSize(32);                  // the pages scroll
    const auto restore = qScopeGuard([] { ApplyFontSize(0); });
    SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"));
    dialog.show();
    QVERIFY(QTest::qWaitForWindowExposed(&dialog));
    // The dialog's own (the lists' popups are windows of their own,
    // polished as they first open: below).
    QList<QAbstractScrollArea*> areas = dialog.findChildren<QAbstractScrollArea*>();
    areas.removeIf(
        [&dialog](const QAbstractScrollArea* area) { return area->window() != &dialog; });
    QVERIFY(areas.size() >= 3);
    for (const QAbstractScrollArea* area : std::as_const(areas)) {
        QVERIFY2(area->verticalScrollBarPolicy() == Qt::ScrollBarAlwaysOff &&
                     area->horizontalScrollBarPolicy() == Qt::ScrollBarAlwaysOff,
                 qPrintable(area->objectName() + u' ' + area->metaObject()->className()));
    }
    // A list's popup, once open: its scroll bar drawn over it too.
    auto* list = Find<QComboBox>(dialog, "fontSizeCombo");
    list->showPopup();
    QTRY_VERIFY(list->view()->isVisible());
    QCOMPARE(list->view()->verticalScrollBarPolicy(), Qt::ScrollBarAlwaysOff);
    QVERIFY(list->view()->findChild<OverlayScrollBar*>(
                QStringLiteral("overlayVerticalScrollBar")) != nullptr);
    QVERIFY(!list->view()->verticalScrollBar()->isVisible());
    list->hidePopup();
    // A page that scrolls: its bar drawn over it.
    const auto scrolls = [](const QAbstractScrollArea* area) {
        return area->isVisible() && area->verticalScrollBar()->maximum() > 0;
    };
    const auto shown = std::find_if(areas.cbegin(), areas.cend(), scrolls);
    QVERIFY(shown != areas.cend());
    QVERIFY((*shown)->findChild<OverlayScrollBar*>(QStringLiteral("overlayVerticalScrollBar")) !=
            nullptr);
}

void TestSettingsDialog::dependents_largerFont_indentedAsFarAsTheCheckBoxText()
{
    // M16 code review: the check box grows with the font (InterfaceStyle);
    // the indent was worked out in the system's font when the dialog was
    // made, short of the larger check box's text.
    ApplyTheme(ThemePreference::Dark);  // the program's style
    ApplyFontSize(24);
    const auto restore = qScopeGuard([] { ApplyFontSize(0); });
    SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"));
    ShowCategory(dialog, QStringLiteral("&Preview Mode"));
    auto* double_page = Find<QCheckBox>(dialog, "doublePageCheck");
    const QStyle* style = double_page->style();
    const int text = style->pixelMetric(QStyle::PM_IndicatorWidth, nullptr, double_page) +
                     style->pixelMetric(QStyle::PM_CheckBoxLabelSpacing, nullptr, double_page);
    QVERIFY2(text > 30, qPrintable(QString::number(text)));  // larger than the system's
    const auto left = [&dialog](const char* name) {
        return Find<QWidget>(dialog, name)->mapTo(&dialog, QPoint()).x();
    };
    QTRY_COMPARE(left("firstPageSingleCheck") - left("doublePageCheck"), text);
    QCOMPARE(left("widePageSingleCheck"), left("firstPageSingleCheck"));
}

void TestSettingsDialog::notes_eachTab_rightUnderTheirSettingWithoutRoomLeft()
{
    // 待處理清單 M8-R3: a note was given the room of more lines than it has,
    // its text in the middle of it, away from the setting it is about. Now as
    // tall as its lines at the top of the room it has, under its setting.
    SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"));
    CategoryList* tabs = Categories(dialog);
    for (int i = 0; i < tabs->CategoryCount(); ++i) {
        ShowCategory(dialog, tabs->CategoryName(i));
        for (QLabel* note : Pages(dialog)->widget(i)->findChildren<QLabel*>()) {
            if (!note->wordWrap() || !IsNote(note) || !note->isVisible()) {
                continue;  // not a note, or not shown (the language's)
            }
            QVERIFY2(note->alignment() & Qt::AlignTop, qPrintable(note->text()));
            QTRY_COMPARE(note->height(), note->heightForWidth(note->width()));
        }
    }
}

void TestSettingsDialog::notes_bothThemes_readableOnThePage()
{
    // R3-U04 (M31.5): the notes and the memory page's captions were drawn
    // in the disabled colour, about 2.2:1 on the light theme's page. In the
    // theme's secondary text colour now, as the welcome screen's: at least
    // 4.5:1 (WCAG AA) in both themes. A note greyed with its setting's row
    // is still drawn so.
    const auto restore = qScopeGuard([] { ApplyTheme(ThemePreference::Dark); });
    for (const ThemePreference theme : {ThemePreference::Light, ThemePreference::Dark}) {
        ApplyTheme(theme);
        SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"), shortcuts_.get());
        CategoryList* tabs = Categories(dialog);
        int checked = 0;
        for (int i = 0; i < tabs->CategoryCount(); ++i) {
            ShowCategory(dialog, tabs->CategoryName(i));
            const QColor page = dialog.palette().color(QPalette::Window);
            for (QLabel* label : Pages(dialog)->widget(i)->findChildren<QLabel*>()) {
                if (!label->isVisible() || !IsNote(label) || label->text().isEmpty()) {
                    continue;
                }
                if (!label->isEnabled() && label->property("settingNote").toBool() &&
                    !label->parentWidget()->isEnabled()) {
                    continue;  // greyed with its row
                }
                QVERIFY2(
                    label->isEnabled(),
                    qPrintable(QStringLiteral("drawn disabled: %1").arg(label->text().left(40))));
                label->ensurePolished();
                const QColor text = label->palette().color(label->foregroundRole());
                const double contrast = ContrastRatio(text, page);
                QVERIFY2(contrast >= 4.5, qPrintable(QStringLiteral("%1 on %2: %3 (%4)")
                                                         .arg(text.name(), page.name())
                                                         .arg(contrast, 0, 'f', 2)
                                                         .arg(label->text().left(40))));
                ++checked;
            }
        }
        QVERIFY2(checked > 10, qPrintable(QString::number(checked)));
    }
}

void TestSettingsDialog::restoreDefaults_general_keepsTheLanguage()
{
    // R2-U138 (M31.5): Restore Defaults (and Restore All) gave the language
    // its default back, Traditional Chinese, and closing the settings asked
    // to restart in it: whoever had chosen English got a language they may
    // not read. The language stays.
    settings_->SetLanguage(QStringLiteral("en"));
    SettingsDialog dialog(*settings_, QStringLiteral("en"));
    Find<QPushButton>(dialog, "appearanceDefaults")->click();
    QCOMPARE(settings_->GetLanguage(), QStringLiteral("en"));
}

void TestSettingsDialog::general_background_customChosenAgain_picksAColour()
{
    // ST-07 (M31.5): with the pages' background already the user's colour
    // ("Custom…"), choosing Custom… in the list again did nothing, the list
    // unchanged: only the swatch beside it picked another.
    settings_->SetPageBackground(
        PageBackground{.kind = PageBackground::Kind::Custom, .custom = QColor(0x80, 0x80, 0x80)});
    SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"));
    int asked = 0;
    dialog.SetColorPicker([&asked](const QColor& /*now*/) -> std::optional<QColor> {
        ++asked;
        return QColor(0x40, 0x40, 0x40);
    });
    QComboBox* combo = Find<QComboBox>(dialog, "backgroundCombo");
    const int custom = combo->findData(static_cast<int>(PageBackground::Kind::Custom));
    QCOMPARE(combo->currentIndex(), custom);
    emit combo->activated(custom);  // chosen again from the list
    QCOMPARE(asked, 1);
    QCOMPARE(settings_->GetPageBackground().custom, QColor(0x40, 0x40, 0x40));
}

void TestSettingsDialog::general_background_keysOntoCustom_pickOnce()
{
    // ST-07 (M31.5): onto Custom… with the keys picks a colour, as M27 has
    // it; once, though both the list's change and its activation come.
    settings_->SetPageBackground(PageBackground{.kind = PageBackground::Kind::Gray});
    SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"));
    ShowCategory(dialog, QStringLiteral("&Viewing"));
    int asked = 0;
    dialog.SetColorPicker([&asked](const QColor& /*now*/) -> std::optional<QColor> {
        ++asked;
        return QColor(0x40, 0x40, 0x40);
    });
    QComboBox* combo = Find<QComboBox>(dialog, "backgroundCombo");
    QCOMPARE(combo->currentIndex() + 1,
             combo->findData(static_cast<int>(PageBackground::Kind::Custom)));
    combo->setFocus();
    QTest::keyClick(combo, Qt::Key_Down);
    QCOMPARE(asked, 1);
    QCOMPARE(settings_->GetPageBackground().kind, PageBackground::Kind::Custom);
}

void TestSettingsDialog::memoryUsage_largerFont_itsPartsLarger()
{
    // R2-U145 (M31.5): the memory page's margins, its legend's spacing and
    // its warning's icon were worked out from the font once, when made: the
    // size of the interface comes after (shown), or changes with the dialog
    // open, and they stayed as small.
    MemoryUsageView view;
    const int before = view.layout()->contentsMargins().left();
    QFont font = view.font();
    font.setPointSizeF(font.pointSizeF() * 2);
    view.setFont(font);
    QTRY_VERIFY2(view.layout()->contentsMargins().left() > before,
                 qPrintable(QString::number(view.layout()->contentsMargins().left())));
}

void TestSettingsDialog::thumbnails_sliders_valuesLinedUp()
{
    // R2-U145 (M31.5): the values of a page's sliders are as wide as the
    // widest, so that the sliders line up (M15); the subfolders' levels
    // (M29) were left out. With the thumbnails' size since M32.5 (the logs'
    // on Advanced before).
    SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"));
    ShowCategory(dialog, QStringLiteral("&Thumbnail Mode"));
    const int width = Find<QLabel>(dialog, "searchLevelsValue")->width();
    for (const char* name : {"thumbnailSizeValue"}) {
        QVERIFY2(Find<QLabel>(dialog, name)->width() == width,
                 qPrintable(QStringLiteral("%1: %2, not %3")
                                .arg(QLatin1String(name))
                                .arg(Find<QLabel>(dialog, name)->width())
                                .arg(width)));
    }
}

void TestSettingsDialog::thumbnails_namesHidden_theirFontSizeGreyed()
{
    // R2-U145 (M31.5): the names' font size stayed enabled with the names
    // not shown under the thumbnails, where it does nothing.
    settings_->SetShowFilenames(false);
    SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"));
    QWidget* row = Find<QWidget>(dialog, "filenameFontSizeRow");
    QVERIFY(!row->isEnabled());
    Find<QCheckBox>(dialog, "showFilenamesCheck")->setChecked(true);
    QVERIFY(row->isEnabled());
    Find<QCheckBox>(dialog, "showFilenamesCheck")->setChecked(false);
    QVERIFY(!row->isEnabled());
}

void TestSettingsDialog::advanced_archiveNames_toldTheArchiveReopens()
{
    // R2-U142 (M31.5): changing how the names in archives are read closes
    // the archive being read and goes back to the thumbnails, without a word
    // on the page. A note says so.
    SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"));
    const QLabel* note = Find<QLabel>(dialog, "archiveNamesNote");
    QVERIFY(note != nullptr);
    QVERIFY2(note->text().contains(QLatin1String("thumbnail"), Qt::CaseInsensitive),
             qPrintable(note->text()));
}

void TestSettingsDialog::labels_ofEachRow_levelWithTheirControl()
{
    // A row's label is level with the control its key goes to, the first of
    // the row: in a row taller for a note or more check boxes, QFormLayout
    // gives the label more height, and its text, in the middle, was lower
    // (M15). The more, the larger the font.
    const auto restore = qScopeGuard([] { ApplyFontSize(0); });
    for (const int font_size : {0, 16}) {
        ApplyFontSize(font_size);
        SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"), shortcuts_.get());
        ShowCategory(dialog, QStringLiteral("&General"));
        // As wide as it would be: offscreen's screen, 800 pixels, is
        // narrower, and a row that does not fit puts its field under its
        // label (M32.5-03).
        dialog.resize(dialog.sizeHint().width(), dialog.height());
        CheckLabelsLevelWithTheirControls(dialog);
        if (QTest::currentTestFailed()) {
            qWarning("font size %d", font_size);
            return;
        }
    }
}

void TestSettingsDialog::numberBoxes_besideASpinBox_theirTextsLevel()
{
    // M21-R2: a number typed or chosen as tall as a spin box, its text where
    // a spin box's is. In the reading width's row the list's text was a pixel
    // higher than that of the spin box beside it: its frame was a pixel
    // shorter (Windows) or taller (Linux), and its text 2 pixels from it,
    // not 3.
    ApplyTheme(ThemePreference::Dark);  // the program's style
    const auto restore = qScopeGuard([] { ApplyFontSize(0); });
    for (const int font_size : {0, 16, 32}) {
        ApplyFontSize(font_size);
        SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"), shortcuts_.get());
        ShowCategory(dialog, QStringLiteral("&Reading Mode"));
        auto* percent = Find<QSpinBox>(dialog, "readingWidthPercentSpin");
        auto* most = Find<QComboBox>(dialog, "readingMaxWidthCombo");
        const auto* percent_text = percent->findChild<QLineEdit*>();
        QVERIFY(percent_text);
        QCOMPARE(most->height(), percent->height());
        QCOMPARE(most->mapTo(&dialog, QPoint()).y(), percent->mapTo(&dialog, QPoint()).y());
        QCOMPARE(most->lineEdit()->geometry().top(), percent_text->geometry().top());
        QCOMPARE(most->lineEdit()->height(), percent_text->height());
        if (QTest::currentTestFailed()) {
            qWarning("font size %d", font_size);
            return;
        }
    }
}

void TestSettingsDialog::numberBoxes_besideASpinBox_theirFramesLineUp()
{
    // M22-01 (acceptance): Fusion draws a spin box's frame a pixel inside the
    // box, above and below; an editable list's filled the box, 2 pixels
    // taller than the spin box's beside it once the two were as tall (M21-R2).
    // The rows of each frame, in the dialog drawn: the first and the last
    // that differ from the background above the box.
    ApplyTheme(ThemePreference::Dark);  // the program's style
    const auto restore = qScopeGuard([] { ApplyFontSize(0); });
    for (const int font_size : {0, 16, 32}) {
        ApplyFontSize(font_size);
        SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"), shortcuts_.get());
        ShowCategory(dialog, QStringLiteral("&Reading Mode"));
        auto* percent = Find<QSpinBox>(dialog, "readingWidthPercentSpin");
        auto* most = Find<QComboBox>(dialog, "readingMaxWidthCombo");
        const QImage image = dialog.grab().toImage();
        const auto frame = [&dialog, &image](const QWidget* box) {
            const QPoint corner = box->mapTo(&dialog, QPoint());
            const int x = corner.x() + box->width() / 3;  // where the text is
            const QRgb background = image.pixel(x, corner.y() - 2);
            int first = -1;
            int last = -1;
            for (int y = corner.y() - 1; y <= corner.y() + box->height(); ++y) {
                if (image.pixel(x, y) != background) {
                    first = first < 0 ? y : first;
                    last = y;
                }
            }
            return std::pair(first, last);
        };
        QCOMPARE(frame(most), frame(percent));
        if (QTest::currentTestFailed()) {
            qWarning("font size %d", font_size);
            return;
        }
    }
}

void TestSettingsDialog::numberBoxes_textOfAnyFont_whereALabelPutsIt()
{
    // M22-01 (acceptance): QLineEdit centres the height of its text's
    // bounding rectangle, which a fallback font makes taller, then sets it on
    // its font's baseline: on Linux the Chinese of an editable list
    // ("不限制", "系統") or of a spin box's suffix ("像素") was 3 pixels
    // higher than the labels beside it, digits were not. Its baseline now
    // where a label (QPainter) puts it, centring the text's line: at the top,
    // with a margin above. Checked by the margins, for the text shown
    // (offscreen has one font for every text).
    ApplyTheme(ThemePreference::Dark);
    const auto restore = qScopeGuard([] { ApplyFontSize(0); });
    for (const int font_size : {0, 16, 32}) {
        ApplyFontSize(font_size);
        SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"), shortcuts_.get());
        ShowCategory(dialog, QStringLiteral("&Reading Mode"));
        QList<QLineEdit*> edits;
        for (QAbstractSpinBox* box : dialog.findChildren<QAbstractSpinBox*>()) {
            edits << box->findChild<QLineEdit*>();
        }
        for (QComboBox* box : dialog.findChildren<QComboBox*>()) {
            if (box->isEditable()) {
                edits << box->lineEdit();
            }
        }
        QVERIFY(edits.size() >= 5);
        for (const QLineEdit* edit : std::as_const(edits)) {
            QVERIFY(edit);
            const QString where = edit->parentWidget()->objectName();
            QVERIFY2((edit->alignment() & Qt::AlignVertical_Mask) == Qt::AlignTop,
                     qPrintable(where));
            QTextLayout layout(edit->displayText(), edit->font(), edit);
            layout.beginLayout();
            const QTextLine line = layout.createLine();
            layout.endLayout();
            const int leading = qCeil(QFontMetricsF(edit->font(), edit).leading());
            const int baseline =
                qRound((edit->height() - leading - line.ascent() - line.descent()) / 2 + leading +
                       line.ascent());
            // At the top, QLineEdit puts the baseline a pixel and the font's
            // ascent below the top.
            QVERIFY2(edit->textMargins().top() + 1 + edit->fontMetrics().ascent() == baseline,
                     qPrintable(QStringLiteral("%1 \"%2\"").arg(where, edit->displayText())));
            QVERIFY2(edit->textMargins().bottom() == -edit->textMargins().top(), qPrintable(where));
        }
        if (QTest::currentTestFailed()) {
            qWarning("font size %d", font_size);
            return;
        }
    }
}

void TestSettingsDialog::spacing_largerFont_growsWithIt()
{
    // The room between a control and its note, and above a group's title, in
    // the interface's font: worked out in the system's when the dialog was
    // made, it stayed as small at 24 points (M15).
    const auto restore = qScopeGuard([] { ApplyFontSize(0); });
    QList<int> under;  // between the reading direction and its note
    QList<int> above;  // above General's second group (the preview's before M28)
    for (const int font_size : {0, 24}) {
        ApplyFontSize(font_size);
        SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"), shortcuts_.get());
        ShowCategory(dialog, QStringLiteral("&Preview Mode"));
        under << Find<QComboBox>(dialog, "readingDirectionCombo")
                     ->parentWidget()
                     ->layout()
                     ->spacing();
        const QList<QWidget*> sections =
            CategoryPage(dialog, QStringLiteral("&General"))
                ->findChildren<QWidget*>(QStringLiteral("settingsSection"));
        QVERIFY(sections.size() >= 2);
        above << sections[1]->layout()->contentsMargins().top();
    }
    QVERIFY2(under[1] > under[0], qPrintable(QStringLiteral("%1, %2").arg(under[0]).arg(under[1])));
    QVERIFY2(above[1] > above[0], qPrintable(QStringLiteral("%1, %2").arg(above[0]).arg(above[1])));
}

void TestSettingsDialog::CheckLabelsLevelWithTheirControls(const SettingsDialog& dialog)
{
    CategoryList* tabs = Categories(dialog);
    QStringList problems;
    int rows = 0;
    for (int i = 0; i < tabs->CategoryCount(); ++i) {
        tabs->SetCurrentCategory(i);
        const QWidget* content =
            Pages(dialog)->widget(i)->findChild<QWidget*>(QStringLiteral("settingsPageContent"));
        if (content == nullptr) {
            continue;  // the shortcuts
        }
        QCoreApplication::sendPostedEvents(nullptr, QEvent::LayoutRequest);
        const QFormLayout* form = FormOf(content->findChild<QLabel*>());
        // The labels of the form's rows, and of the rows of their own that
        // hold their label (the presets, M32-03), not the groups' titles.
        QList<const QLabel*> labels;
        for (int row = 0; row < form->rowCount(); ++row) {
            if (const QLayoutItem* item = form->itemAt(row, QFormLayout::LabelRole)) {
                labels << qobject_cast<const QLabel*>(item->widget());
            }
            const QLayoutItem* spanning = form->itemAt(row, QFormLayout::SpanningRole);
            if (spanning != nullptr && spanning->widget() != nullptr &&
                spanning->widget()->objectName() != QLatin1String("settingsSection")) {
                for (const QLabel* label : spanning->widget()->findChildren<const QLabel*>(
                         QString(), Qt::FindDirectChildrenOnly)) {
                    labels << label;
                }
            }
        }
        for (const QLabel* label : std::as_const(labels)) {
            if (label == nullptr || label->buddy() == nullptr || !label->buddy()->isVisible()) {
                continue;
            }
            const QWidget* control = label->buddy();
            // A choice of buttons (the presets, M32): its key goes to the one
            // checked, the label level with the first.
            if (const auto* first = control->findChild<QRadioButton*>();
                first != nullptr && control->focusProxy() != nullptr) {
                control = first;
            }
            const int label_middle = label->mapTo(content, label->rect().center()).y();
            const int control_middle = control->mapTo(content, control->rect().center()).y();
            if (std::abs(label_middle - control_middle) > 1) {
                problems << QStringLiteral("%1 %2, %3")
                                .arg(label->text())
                                .arg(label_middle)
                                .arg(control_middle);
            }
            ++rows;
        }
    }
    QVERIFY(rows >= 30);
    QVERIFY2(problems.isEmpty(), qPrintable(problems.join(u'\n')));
}

void TestSettingsDialog::reading_tab_hasTheReadingSettingsAndAppliesThem()
{
    // docs/milestones/M14-reading-mode.md, 圖 3: the page width's two numbers
    // in a row, in the order of the language's words; written at once.
    settings_->SetReadingWidthPercent(80);
    settings_->SetReadingMaxWidth(1600);
    settings_->SetReadingPageGap(4);
    SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"));
    QSignalSpy changed(&dialog, &SettingsDialog::SettingsChanged);
    auto* percent = Find<QSpinBox>(dialog, "readingWidthPercentSpin");
    auto* most = Find<QComboBox>(dialog, "readingMaxWidthCombo");   // typed or chosen (M16)
    auto* mode = Find<QComboBox>(dialog, "readingWidthModeCombo");  // M14-01
    auto* gap = Find<QSpinBox>(dialog, "readingPageGapSpin");
    auto* smooth = Find<QCheckBox>(dialog, "readingSmoothScrollingCheck");
    QCOMPARE(percent->value(), 80);
    QCOMPARE(percent->maximum(), 400);
    QCOMPARE(most->currentText(), QStringLiteral("1600 pixels"));
    QCOMPARE(mode->count(), 2);
    QCOMPARE(mode->currentIndex(), 0);  // the percent
    QVERIFY(percent->isEnabled());
    QCOMPARE(gap->value(), 4);
    QVERIFY(smooth->isChecked());
    const QLayout* row = Find<QWidget>(dialog, "readingWidthRow")->layout();
    QVERIFY(row->indexOf(percent) >= 0);
    QVERIFY(row->indexOf(percent) < row->indexOf(most));  // in English

    percent->setValue(60);
    QCOMPARE(settings_->GetReadingWidthPercent(), 60);
    mode->setCurrentIndex(1);  // the original size: no percent, no limit
    QVERIFY(settings_->GetReadingOriginalSize());
    QVERIFY(!percent->isEnabled());
    QVERIFY(!most->isEnabled());
    mode->setCurrentIndex(0);
    QVERIFY(!settings_->GetReadingOriginalSize());
    QVERIFY(most->isEnabled());
    Choose(most, 0);  // the first of the list (M16)
    QCOMPARE(settings_->GetReadingMaxWidth(), 0);
    QCOMPARE(most->currentText(), QStringLiteral("No limit"));
    TypeInto(most, QStringLiteral("50"));  // below the least there is: the least
    QCOMPARE(most->currentText(), QStringLiteral("100 pixels"));
    QCOMPARE(settings_->GetReadingMaxWidth(), 100);
    gap->setValue(10);
    QCOMPARE(settings_->GetReadingPageGap(), 10);
    smooth->setChecked(false);
    QVERIFY(!settings_->GetReadingSmoothScrolling());
    // M14-08: opening images on the General tab; M14-01. The control bars on
    // General's layout since M28.
    QVERIFY(changed.count() >= 7);
}

void TestSettingsDialog::shortcuts_readingMode_listedWithItsKeys()
{
    // docs/milestones/M14-reading-mode.md, 快速鍵, the page width's named for
    // it; 3 among the global ones. By kind as in the preview mode (M26-07):
    // turning pages, scrolling, zooming, the others; the folders and zooming
    // in and out global, the animation's their group, the first and the last
    // page after the previous one, named as in the menu (M26.5).
    SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"), shortcuts_.get());
    const QTreeWidget* tree = Find<QTreeWidget>(dialog, "shortcutTree");
    QCOMPARE(ShortcutItem(dialog, QStringLiteral("Reading Mode"))->text(1),
             Native(QKeySequence(Qt::Key_3)));
    const QTreeWidgetItem* reading = tree->topLevelItem(6);
    QCOMPARE(reading->text(0), QStringLiteral("Reading Mode"));
    QStringList actions;
    QStringList keys;
    for (int i = 0; i < reading->childCount(); ++i) {
        actions << reading->child(i)->text(0);
        keys << reading->child(i)->text(1);
    }
    QCOMPARE(actions, (QStringList{"Next Page", "Previous Page", "First Page", "Last Page",
                                   "Go to Page", "Scroll Down", "Scroll Up", "Page Down", "Page Up",
                                   "Fit the Window Width", "Original Size",
                                   "Toggle the Original Size", "Type In the Page Width",
                                   "Switch the Scaling Quality", "Show or Hide the Control Bars",
                                   "Leave Full Screen or the Reading Mode"}));  // M26
    QCOMPARE(keys.at(0), Native(QKeySequence(Qt::Key_Right)));
    QCOMPARE(keys.at(2), Native(QKeySequence(Qt::Key_Home)));
    QCOMPARE(keys.at(3), Native(QKeySequence(Qt::Key_End)));
    QCOMPARE(keys.at(5), Native(QKeySequence(Qt::Key_Down)));
    QCOMPARE(keys.at(7), QStringLiteral("%1, %2").arg(Native(QKeySequence(Qt::Key_Space)),
                                                      Native(QKeySequence(Qt::Key_PageDown))));
    QCOMPARE(keys.at(9), Native(QKeySequence(Qt::CTRL | Qt::Key_0)));
    QCOMPARE(keys.at(10), Native(QKeySequence(Qt::CTRL | Qt::Key_1)));  // M14-01
    QCOMPARE(keys.at(11), Native(QKeySequence(Qt::Key_M)));
    QVERIFY(keys.at(12).isEmpty());  // the width typed in: none unless set
    QCOMPARE(keys.at(13), Native(QKeySequence(Qt::Key_I)));
    QCOMPARE(keys.at(14), Native(QKeySequence(Qt::Key_Tab)));
    QCOMPARE(keys.at(15), Native(QKeySequence(Qt::Key_Escape)));
}

void TestSettingsDialog::lists_windowDestroyedOnceClosed_openChooseAndCloseAgain()
{
    // M22-03: on WSLg a list closed after an item was chosen with the mouse
    // stayed on the desktop; there its window of the platform is destroyed
    // once it closes (HiddenPopupDestroyer, main.cpp). The list opens again
    // with a new one, and an item chosen with the mouse closes it again.
    const HiddenPopupDestroyer destroyer;
    SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"));
    ShowCategory(dialog, QStringLiteral("&Preview Mode"));
    auto* direction = Find<QComboBox>(dialog, "readingDirectionCombo");
    QAbstractItemView* view = direction->view();
    QWidget* popup = view->window();
    for (int round = 0; round < 2; ++round) {
        direction->showPopup();
        QTRY_VERIFY(popup->isVisible());
        QVERIFY(popup->windowHandle()->handle() != nullptr);
        const int other = (direction->currentIndex() + 1) % direction->count();
        const QRect item = view->visualRect(view->model()->index(other, 0));
        QTest::mouseClick(view->viewport(), Qt::LeftButton, {}, item.center());
        QTRY_VERIFY(!popup->isVisible());
        QCOMPARE(direction->currentIndex(), other);
        QTRY_VERIFY(popup->windowHandle()->handle() == nullptr);
    }
}

void TestSettingsDialog::shortcuts_list_hasTheActionsThatWorkNow()
{
    SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"), shortcuts_.get());
    const QTreeWidget* tree = Find<QTreeWidget>(dialog, "shortcutTree");
    QStringList contexts;
    for (int i = 0; i < tree->topLevelItemCount(); ++i) {
        contexts << tree->topLevelItem(i)->text(0);
    }
    // M14: the reading mode's too; M26.5 the animation's, and the file
    // operations and the bookmarks apart from the global ones (圖 1).
    QCOMPARE(contexts,
             (QStringList{QStringLiteral("Global"), QStringLiteral("File Operations"),
                          QStringLiteral("Bookmarks"), QStringLiteral("Animation"),
                          QStringLiteral("Thumbnail Mode"), QStringLiteral("Preview Mode"),
                          QStringLiteral("Reading Mode")}));
    QVERIFY(ShortcutItem(dialog, QStringLiteral("Select All")) != nullptr);
    QVERIFY(ShortcutItem(dialog, QStringLiteral("Copy Image")) != nullptr);
    QCOMPARE(ShortcutItem(dialog, QStringLiteral("Rename"))->text(1),
             Native(QKeySequence(Qt::Key_F2)));
    QCOMPARE(ShortcutItem(dialog, QStringLiteral("Select All"))->text(1),
             Native(QKeySequence(Qt::CTRL | Qt::Key_A)));
    QCOMPARE(ShortcutItem(dialog, QStringLiteral("Refresh"))->text(1),
             Native(QKeySequence(Qt::Key_F5)));
    // M6.5: the files' cut, copy and paste, as in Explorer.
    QCOMPARE(ShortcutItem(dialog, QStringLiteral("Cut"))->text(1),
             Native(QKeySequence(Qt::CTRL | Qt::Key_X)));
    QCOMPARE(ShortcutItem(dialog, QStringLiteral("Copy"))->text(1),
             Native(QKeySequence(Qt::CTRL | Qt::Key_C)));
    QCOMPARE(ShortcutItem(dialog, QStringLiteral("Paste"))->text(1),
             Native(QKeySequence(Qt::CTRL | Qt::Key_V)));
    QCOMPARE(ShortcutItem(dialog, QStringLiteral("Undo"))->text(1),
             Native(QKeySequence(Qt::CTRL | Qt::Key_Z)));
    QCOMPARE(ShortcutItem(dialog, QStringLiteral("Copy Image"))->text(1),
             Native(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_C)));
    // M7: between the thumbnails and the preview mode.
    QCOMPARE(ShortcutItem(dialog, QStringLiteral("Thumbnail Mode"))->text(1),
             Native(QKeySequence(Qt::Key_1)));  // M14-09: 1, 2, 3 in this order
    QCOMPARE(ShortcutItem(dialog, QStringLiteral("Preview Mode"))->text(1),
             Native(QKeySequence(Qt::Key_2)));
    // M26 (表 1): Alt+Enter beside it.
    QCOMPARE(ShortcutItem(dialog, QStringLiteral("Toggle Full Screen"))->text(1),
             QStringLiteral("%1, %2").arg(Native(QKeySequence(Qt::Key_F11)),
                                          Native(QKeySequence(Qt::ALT | Qt::Key_Return))));
    // M8: the debug overlay, named for what it shows since M32 (R2-U24); no
    // key (R2-U90).
    QCOMPARE(ShortcutItem(dialog, QStringLiteral("Performance Information (Debugging)"))->text(1),
             QString());
    // The preview mode's (docs/milestones/M7-preview-mode.md, 快速鍵), named
    // as in the menus where they are there too; by kind (M26-07): turning
    // pages, scrolling, zooming, double pages, the others. The folders and
    // zooming in and out global, the animation's their group; the arrow keys
    // turn the pages right and left (M26.5).
    const QTreeWidgetItem* preview = tree->topLevelItem(5);
    QStringList actions;
    for (int i = 0; i < preview->childCount(); ++i) {
        actions << preview->child(i)->text(0);
    }
    QCOMPARE(actions, (QStringList{"Turn Page Left to Right",
                                   "Turn Page Right to Left",
                                   "Next Page",
                                   "Previous Page",
                                   "First Page",
                                   "Last Page",
                                   "Go to Page",
                                   "Scroll Down",
                                   "Scroll Up",
                                   "Page Down",
                                   "Page Up",
                                   "Fit in Window",
                                   "Original Size",
                                   "Type In the Scale",  // M14
                                   "Switch the Display Mode",
                                   "Double Page",
                                   "Cover on Its Own",
                                   "Wide Pages on Their Own",
                                   "Shift Pages: Blank Page Before",
                                   "Shift Pages: Blank Page After",
                                   "Switch the Scaling Quality",
                                   "Rotate Right",
                                   "Rotate Left",
                                   "Flip Horizontally",  // M27
                                   "Flip Vertically",
                                   "Show or Hide the Control Bars",
                                   "Leave Full Screen or the Preview Mode"}));  // M26
    const QTreeWidgetItem* animation = tree->topLevelItem(3);
    actions.clear();
    for (int i = 0; i < animation->childCount(); ++i) {
        actions << animation->child(i)->text(0);
    }
    QCOMPARE(actions, (QStringList{"Play or Pause the Animation", "Next Frame of the Animation",
                                   "Previous Frame of the Animation", "Play the Animation Faster",
                                   "Play the Animation Slower", "Restore the Playback Speed",
                                   "Autoplay Animations", "Loop Animations"}));
    // M26.5: the arrow keys on their own actions, the next page PageDown.
    QCOMPARE(ShortcutItem(dialog, QStringLiteral("Turn Page Left to Right"))->text(1),
             Native(QKeySequence(Qt::Key_Right)));
    QCOMPARE(ShortcutItem(dialog, QStringLiteral("Turn Page Right to Left"))->text(1),
             Native(QKeySequence(Qt::Key_Left)));
    QCOMPARE(ShortcutItem(dialog, QStringLiteral("Next Page"))->text(1),
             Native(QKeySequence(Qt::Key_PageDown)));
    QCOMPARE(ShortcutItem(dialog, QStringLiteral("Previous Page"))->text(1),
             Native(QKeySequence(Qt::Key_PageUp)));
    QCOMPARE(ShortcutItem(dialog, QStringLiteral("Leave Full Screen or the Preview Mode"))->text(1),
             Native(QKeySequence(Qt::Key_Escape)));
    QCOMPARE(ShortcutItem(dialog, QStringLiteral("First Page"))->text(1),
             Native(QKeySequence(Qt::Key_Home)));
    QCOMPARE(ShortcutItem(dialog, QStringLiteral("Rotate Right"))->text(1),
             Native(QKeySequence(Qt::Key_R)));
    // M27 (設計重點 6).
    QCOMPARE(ShortcutItem(dialog, QStringLiteral("Flip Horizontally"))->text(1),
             Native(QKeySequence(Qt::Key_H)));
    QCOMPARE(ShortcutItem(dialog, QStringLiteral("Flip Vertically"))->text(1),
             Native(QKeySequence(Qt::Key_V)));
    // M11 (docs/milestones/M11-interpolation.md, 介面).
    QCOMPARE(ShortcutItem(dialog, QStringLiteral("Switch the Scaling Quality"))->text(1),
             Native(QKeySequence(Qt::Key_I)));
    // M12 (docs/milestones/M12-animation.md, 介面).
    QCOMPARE(ShortcutItem(dialog, QStringLiteral("Play or Pause the Animation"))->text(1),
             Native(QKeySequence(Qt::Key_P)));
    QCOMPARE(ShortcutItem(dialog, QStringLiteral("Next Frame of the Animation"))->text(1),
             Native(QKeySequence(Qt::Key_Period)));
    QCOMPARE(ShortcutItem(dialog, QStringLiteral("Previous Frame of the Animation"))->text(1),
             Native(QKeySequence(Qt::Key_Comma)));
    QCOMPARE(ShortcutItem(dialog, QStringLiteral("Play the Animation Faster"))->text(1),
             Native(QKeySequence(Qt::Key_BracketRight)));
    QCOMPARE(ShortcutItem(dialog, QStringLiteral("Play the Animation Slower"))->text(1),
             Native(QKeySequence(Qt::Key_BracketLeft)));
    QCOMPARE(ShortcutItem(dialog, QStringLiteral("Restore the Playback Speed"))->text(1),
             Native(QKeySequence(Qt::Key_Backslash)));  // M12-01
    // M13 (docs/milestones/M13-double-page.md, 圖 5; M13-01).
    QCOMPARE(ShortcutItem(dialog, QStringLiteral("Double Page"))->text(1),
             Native(QKeySequence(Qt::Key_D)));
    QCOMPARE(ShortcutItem(dialog, QStringLiteral("Shift Pages: Blank Page Before"))->text(1),
             Native(QKeySequence(Qt::SHIFT | Qt::Key_D)));
    QCOMPARE(ShortcutItem(dialog, QStringLiteral("Shift Pages: Blank Page After"))->text(1),
             Native(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_D)));
    QCOMPARE(ShortcutItem(dialog, QStringLiteral("Cover on Its Own"))->text(1),
             Native(QKeySequence(Qt::Key_C)));  // M13-02
    QCOMPARE(ShortcutItem(dialog, QStringLiteral("Wide Pages on Their Own"))->text(1),
             Native(QKeySequence(Qt::Key_W)));
}

void TestSettingsDialog::shortcuts_showAll_theBasicActionsOrAllInOrder()
{
    // docs/milestones/M26.5-shared-actions.md, 圖 1: the groups, and the
    // actions of each, in its order (the global ones no longer as the menus
    // have them, M15). Show All not pressed, those changed most (圖 1, 2:
    // those without ＊), in the groups that have them; pressed again, those
    // again.
    SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"), shortcuts_.get());
    const QTreeWidget* tree = Find<QTreeWidget>(dialog, "shortcutTree");
    QPushButton* show_all = Find<QPushButton>(dialog, "shortcutShowAll");
    QVERIFY(show_all != nullptr);
    // Each group shown, with the actions shown in it.
    const auto shown = [tree] {
        QStringList groups;
        for (int i = 0; i < tree->topLevelItemCount(); ++i) {
            const QTreeWidgetItem* group = tree->topLevelItem(i);
            if (group->isHidden()) {
                continue;
            }
            QStringList actions;
            for (int j = 0; j < group->childCount(); ++j) {
                if (!group->child(j)->isHidden()) {
                    actions << group->child(j)->text(0);
                }
            }
            groups << group->text(0) + u": " + actions.join(u", ");
        }
        return groups;
    };
    const auto group = [](const QString& name, const QStringList& actions) -> QString {
        return name + u": " + actions.join(u", ");
    };
    const QStringList basic{
        group(QStringLiteral("Global"),
              {"Open File", "Open Folder", "Thumbnail Mode", "Preview Mode", "Reading Mode",
               "Zoom In", "Zoom Out", "Toggle Full Screen", "Folder Tree", "Next Folder",
               "Previous Folder"}),
        group(QStringLiteral("Preview Mode"),
              {"Turn Page Left to Right", "Turn Page Right to Left", "Next Page", "Previous Page",
               "Scroll Down", "Scroll Up", "Page Down", "Page Up", "Fit in Window", "Original Size",
               "Switch the Display Mode", "Double Page"}),
        group(QStringLiteral("Reading Mode"),
              {"Next Page", "Previous Page", "Scroll Down", "Scroll Up", "Page Down", "Page Up",
               "Fit the Window Width", "Original Size", "Toggle the Original Size"})};
    const QStringList all{
        group(QStringLiteral("Global"), {"Open File",
                                         "Open Folder",
                                         "Thumbnail Mode",
                                         "Preview Mode",
                                         "Reading Mode",
                                         "Zoom In",
                                         "Zoom Out",
                                         "Toggle Full Screen",
                                         "Immersive Mode",  // M28.5
                                         "Folder Tree",     // M28.5
                                         "Refresh",
                                         "Back",
                                         "Forward",
                                         "Up",
                                         "Go to the Address Bar",  // M28
                                         "Next Folder",
                                         "Previous Folder",
                                         "Reading History Manager",  // M30, M32.5-05
                                         "Image Information",
                                         "Error List",
                                         "Performance Information (Debugging)",
                                         "Settings",
                                         "User Guide",  // M30-09
                                         "Exit"}),
        group(QStringLiteral("File Operations"),
              {"Open with External Program",
               ShortcutsPage::ActionText(KeyContext::Global, KeyAction::ShowInExplorer),
               "New Folder", "Delete", "Rename", "Undo", "Redo",  // M29.5
               "Cut", "Copy", "Paste", "Copy Image"}),
        group(QStringLiteral("Bookmarks"),
              {"Bookmarks Bar", "Bookmark This Location", "Bookmark Manager"}),
        group(QStringLiteral("Animation"),
              {"Play or Pause the Animation", "Next Frame of the Animation",
               "Previous Frame of the Animation", "Play the Animation Faster",
               "Play the Animation Slower", "Restore the Playback Speed", "Autoplay Animations",
               "Loop Animations"}),
        group(QStringLiteral("Thumbnail Mode"),
              {"Open", "Select All", "Search", "Expand All Groups", "Collapse All Groups",
               "Select Next", "Select Previous", "Select Up", "Select Down"}),
        group(QStringLiteral("Preview Mode"), {"Turn Page Left to Right",
                                               "Turn Page Right to Left",
                                               "Next Page",
                                               "Previous Page",
                                               "First Page",
                                               "Last Page",
                                               "Go to Page",
                                               "Scroll Down",
                                               "Scroll Up",
                                               "Page Down",
                                               "Page Up",
                                               "Fit in Window",
                                               "Original Size",
                                               "Type In the Scale",
                                               "Switch the Display Mode",
                                               "Double Page",
                                               "Cover on Its Own",
                                               "Wide Pages on Their Own",
                                               "Shift Pages: Blank Page Before",
                                               "Shift Pages: Blank Page After",
                                               "Switch the Scaling Quality",
                                               "Rotate Right",
                                               "Rotate Left",
                                               "Flip Horizontally",
                                               "Flip Vertically",
                                               "Show or Hide the Control Bars",
                                               "Leave Full Screen or the Preview Mode"}),
        group(QStringLiteral("Reading Mode"),
              {"Next Page", "Previous Page", "First Page", "Last Page", "Go to Page", "Scroll Down",
               "Scroll Up", "Page Down", "Page Up", "Fit the Window Width", "Original Size",
               "Toggle the Original Size", "Type In the Page Width", "Switch the Scaling Quality",
               "Show or Hide the Control Bars", "Leave Full Screen or the Reading Mode"})};
    QVERIFY(!show_all->isChecked());
    QCOMPARE(shown(), basic);
    show_all->click();
    QVERIFY(show_all->isChecked());
    QCOMPARE(shown(), all);
    show_all->click();
    QVERIFY(!show_all->isChecked());
    QCOMPARE(shown(), basic);
}

void TestSettingsDialog::shortcuts_list_everyActionThatCanHaveAKey()
{
    // Each action of a context, with a default key or without, is listed to
    // be changed (M15: Image Information and Error List were left out since
    // M10, their keys Ctrl+I and Ctrl+E not to be changed); the global ones
    // in three groups (M26.5, 圖 1).
    SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"), shortcuts_.get());
    const QTreeWidget* tree = Find<QTreeWidget>(dialog, "shortcutTree");
    const QList<std::pair<KeyContext, QStringList>> contexts{
        {KeyContext::Global,
         {QStringLiteral("Global"), QStringLiteral("File Operations"),
          QStringLiteral("Bookmarks")}},
        {KeyContext::Animation, {QStringLiteral("Animation")}},
        {KeyContext::ThumbnailMode, {QStringLiteral("Thumbnail Mode")}},
        {KeyContext::PreviewMode, {QStringLiteral("Preview Mode")}},
        {KeyContext::ReadingMode, {QStringLiteral("Reading Mode")}}};
    for (const auto& [context, groups] : contexts) {
        QStringList listed;
        for (const QString& group : groups) {
            const QList<QTreeWidgetItem*> found = tree->findItems(group, Qt::MatchExactly);
            QCOMPARE(found.size(), 1);
            for (int i = 0; i < found.first()->childCount(); ++i) {
                listed << found.first()->child(i)->text(0);
            }
        }
        for (const auto& [action, key] : shortcuts_->GetAllShortcuts(context)) {
            const QString name = ShortcutsPage::ActionText(context, action);
            QVERIFY2(listed.contains(name), qPrintable(groups.first() + u": " + name));
        }
        QCOMPARE(listed.size(), int(shortcuts_->GetAllShortcuts(context).size()));
    }
}

void TestSettingsDialog::shortcuts_search_byTheNameOrTheKey()
{
    // M15 (待確認問題 7): one box for the names and the keys; only what
    // matches is shown, with its context; a context's name shows all of it.
    SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"), shortcuts_.get());
    auto* search = Find<QLineEdit>(dialog, "shortcutSearch");
    QVERIFY(search != nullptr);
    const QTreeWidget* tree = Find<QTreeWidget>(dialog, "shortcutTree");
    const auto shown = [tree] {
        QStringList names;
        for (int i = 0; i < tree->topLevelItemCount(); ++i) {
            const QTreeWidgetItem* group = tree->topLevelItem(i);
            for (int j = 0; j < group->childCount(); ++j) {
                if (!group->isHidden() && !group->child(j)->isHidden()) {
                    names << group->text(0) + u": " + group->child(j)->text(0);
                }
            }
        }
        return names;
    };
    const qsizetype all = shown().size();
    // The folders beside global since M26.5, once; a new folder among the
    // file operations, listed only with Show All (圖 1) but searched.
    search->setText(QStringLiteral("folder"));
    QCOMPARE(shown(), (QStringList{QStringLiteral("Global: Open Folder"),
                                   QStringLiteral("Global: Folder Tree"),  // M28.5
                                   QStringLiteral("Global: Next Folder"),
                                   QStringLiteral("Global: Previous Folder"),
                                   QStringLiteral("File Operations: New Folder")}));
    for (int i = 0; i < tree->topLevelItemCount(); ++i) {
        QCOMPARE(tree->topLevelItem(i)->isHidden(), i > 1);  // the global ones only
    }
    search->setText(Native(QKeySequence(Qt::CTRL | Qt::Key_G)).toLower());
    QCOMPARE(shown(), (QStringList{QStringLiteral("Preview Mode: Go to Page"),
                                   QStringLiteral("Reading Mode: Go to Page")}));
    QVERIFY(tree->topLevelItem(0)->isHidden());   // nothing global
    QVERIFY(!tree->topLevelItem(5)->isHidden());  // the preview mode's
    search->setText(QStringLiteral("Thumbnail Mode"));
    const QStringList thumbnails = shown();
    QVERIFY(thumbnails.contains(QStringLiteral("Global: Thumbnail Mode")));
    QVERIFY(thumbnails.contains(QStringLiteral("Thumbnail Mode: Select All")));
    QVERIFY(thumbnails.contains(QStringLiteral("Thumbnail Mode: Search")));
    search->clear();
    QCOMPARE(shown().size(), all);
}

void TestSettingsDialog::shortcuts_searchHidesTheSelected_noneSelected()
{
    // A key recorded goes to the selected action: not one hidden by the
    // search.
    SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"), shortcuts_.get());
    SelectShortcut(dialog, QStringLiteral("Refresh"));
    for (int box = 1; box <= 3; ++box) {
        QVERIFY(KeyBox(dialog, box)->isEnabled());
    }
    Find<QLineEdit>(dialog, "shortcutSearch")->setText(QStringLiteral("folder"));
    QVERIFY(Find<QTreeWidget>(dialog, "shortcutTree")->currentItem() == nullptr);
    for (int box = 1; box <= 3; ++box) {
        QVERIFY(!KeyBox(dialog, box)->isEnabled());  // M26: each of the three
    }
}

void TestSettingsDialog::shortcuts_searchThenKeysChange_listedByTheKeysNow()
{
    // A key searched for, then the keys changed (an import, Reset All, a
    // key recorded): the list shows the actions with that key now. The one
    // changed while selected stays, so that what it has now is seen.
    SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"), shortcuts_.get());
    auto* page = dialog.findChild<ShortcutsPage*>();
    auto* search = Find<QLineEdit>(dialog, "shortcutSearch");
    const QTreeWidgetItem* refresh = ShortcutItem(dialog, QStringLiteral("Refresh"));
    search->setText(Native(QKeySequence(Qt::Key_F6)));  // no action's
    QVERIFY(refresh->isHidden());
    page->Import(QJsonObject{{QStringLiteral("global"),
                              QJsonObject{{QStringLiteral("refresh"), QStringLiteral("F6")}}}});
    QVERIFY(!refresh->isHidden());
    QVERIFY(!refresh->parent()->isHidden());
    ShortcutsPageOf(dialog)->SetMessageBoxShown(AnswerYes);  // Reset All asks (R2-U137)
    Find<QPushButton>(dialog, "shortcutResetAll")->click();
    QVERIFY(refresh->isHidden());

    search->setText(Native(QKeySequence(Qt::Key_F5)));
    QVERIFY(!refresh->isHidden());
    SelectShortcut(dialog, QStringLiteral("Refresh"));
    Record(dialog, QKeySequence(Qt::Key_F7));
    QVERIFY(!refresh->isHidden());
    QCOMPARE(Find<QTreeWidget>(dialog, "shortcutTree")->currentItem(), refresh);
}

void TestSettingsDialog::shortcuts_severalKeys_listedAndFoundByEach()
{
    // M26 (設計重點 6.3): every key of an action in the list, the search
    // finding it by any of them; bold as the keys are not the defaults.
    QVERIFY(shortcuts_->SetShortcuts(KeyContext::Global, KeyAction::Refresh,
                                     {QKeySequence(Qt::Key_F5), QKeySequence(Qt::Key_F6)}));
    SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"), shortcuts_.get());
    QTreeWidgetItem* refresh = ShortcutItem(dialog, QStringLiteral("Refresh"));
    QCOMPARE(refresh->text(1), QStringLiteral("F5, F6"));
    QVERIFY(refresh->font(1).bold());
    Find<QLineEdit>(dialog, "shortcutSearch")->setText(QStringLiteral("F6"));
    QVERIFY(!refresh->isHidden());
    QVERIFY(ShortcutItem(dialog, QStringLiteral("Up"))->isHidden());
}

void TestSettingsDialog::shortcuts_tab_fromTheTopDown()
{
    // Tab goes as the controls are laid out: the search at the top first (it
    // came last, M15), Show All beside it (M26.5), the buttons at the bottom
    // from the left. The key boxes
    // one after the other, each with its Clear (M26): Refresh has one key, the
    // other two boxes nothing to clear.
    SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"), shortcuts_.get());
    ShowCategory(dialog, QStringLiteral("&Keyboard Shortcuts"));
    SelectShortcut(dialog, QStringLiteral("Refresh"));  // its buttons usable
    CategoryList* bar = Categories(dialog);
    bar->setFocus();
    QStringList order;
    for (int step = 0; step < 11; ++step) {
        QTest::keyClick(dialog.focusWidget(), Qt::Key_Tab);
        const QWidget* focus = dialog.focusWidget();
        while (focus != nullptr && !focus->objectName().startsWith(QLatin1String("shortcut"))) {
            focus = focus->parentWidget();  // the key box's own line edit
        }
        order << (focus != nullptr ? focus->objectName() : QStringLiteral("(other)"));
    }
    QCOMPARE(order,
             (QStringList{QStringLiteral("shortcutSearch"), QStringLiteral("shortcutShowAll"),
                          QStringLiteral("shortcutTree"), QStringLiteral("shortcutEdit1"),
                          QStringLiteral("shortcutClear1"), QStringLiteral("shortcutEdit2"),
                          QStringLiteral("shortcutEdit3"), QStringLiteral("shortcutReset"),
                          QStringLiteral("shortcutImport"), QStringLiteral("shortcutExport"),
                          QStringLiteral("shortcutResetAll")}));
}

void TestSettingsDialog::shortcuts_escapeInTheSearch_clearsItBeforeClosing()
{
    // Esc there clears what is searched for, and only then closes the
    // settings, as anywhere in the dialog.
    SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"), shortcuts_.get());
    ShowCategory(dialog, QStringLiteral("&Keyboard Shortcuts"));
    auto* search = Find<QLineEdit>(dialog, "shortcutSearch");
    search->setFocus();
    QTest::keyClicks(search, QStringLiteral("page"));
    QTest::keyClick(search, Qt::Key_Escape);
    QVERIFY(search->text().isEmpty());
    QVERIFY(dialog.isVisible());
    QTest::keyClick(search, Qt::Key_Escape);
    QVERIFY(!dialog.isVisible());
}

void TestSettingsDialog::shortcuts_exportThenImport_theSameShortcuts()
{
    // M15 (待確認問題 5、6): the shortcuts changed, written to a file; read
    // back after resetting them all, the same, saved and listed.
    const QKeySequence select_all(Qt::CTRL | Qt::SHIFT | Qt::Key_A);
    QVERIFY(
        shortcuts_->SetShortcuts(KeyContext::ThumbnailMode, KeyAction::SelectAll, {select_all}));
    QVERIFY(shortcuts_->SetShortcuts(KeyContext::Global, KeyAction::Refresh,
                                     {QKeySequence(Qt::Key_F6)}));
    SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"), shortcuts_.get());
    auto* page = dialog.findChild<ShortcutsPage*>();
    QVERIFY(page != nullptr);
    QVERIFY(Find<QPushButton>(dialog, "shortcutImport") != nullptr);
    QVERIFY(Find<QPushButton>(dialog, "shortcutExport") != nullptr);
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("shortcuts.json"));
    QString error;
    QVERIFY2(page->ExportTo(path, &error), qPrintable(error));

    ShortcutsPageOf(dialog)->SetMessageBoxShown(AnswerYes);  // Reset All asks (R2-U137)
    Find<QPushButton>(dialog, "shortcutResetAll")->click();
    QVERIFY(settings_->GetKeyboardShortcuts().isEmpty());
    QFile file(path);
    QVERIFY(file.open(QIODevice::ReadOnly));
    const std::optional<QJsonObject> read = ReadShortcutFile(file.readAll());
    QVERIFY(read.has_value());
    QSignalSpy changed(&dialog, &SettingsDialog::SettingsChanged);
    QVERIFY(page->Import(*read).isEmpty());
    QCOMPARE(shortcuts_->GetShortcut(KeyContext::ThumbnailMode, KeyAction::SelectAll), select_all);
    QCOMPARE(shortcuts_->GetShortcut(KeyContext::Global, KeyAction::Refresh),
             QKeySequence(Qt::Key_F6));
    QCOMPARE(settings_->GetKeyboardShortcuts(), shortcuts_->SaveToSettings());
    QCOMPARE(changed.count(), 1);
    QCOMPARE(ShortcutItem(dialog, QStringLiteral("Select All"))->text(1), Native(select_all));
}

void TestSettingsDialog::shortcuts_import_replacesAndSaysWhatWasLeftOut()
{
    // In place of the current ones: an action the file does not have goes
    // back to its default. What it left out or changed is said; the key of
    // an action not changed goes to the file's (M9.5-R3).
    QVERIFY(shortcuts_->SetShortcuts(KeyContext::ThumbnailMode, KeyAction::SelectAll,
                                     {QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_A)}));
    SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"), shortcuts_.get());
    auto* page = dialog.findChild<ShortcutsPage*>();
    const QList<ShortcutLoadIssue> issues = page->Import(
        QJsonObject{{QStringLiteral("global"),
                     QJsonObject{{QStringLiteral("refresh"), QStringLiteral("C")},
                                 {QStringLiteral("no_such_action"), QStringLiteral("F9")}}}});
    QCOMPARE(shortcuts_->GetShortcut(KeyContext::ThumbnailMode, KeyAction::SelectAll),
             QKeySequence(Qt::CTRL | Qt::Key_A));
    QCOMPARE(shortcuts_->GetShortcut(KeyContext::Global, KeyAction::Refresh),
             QKeySequence(Qt::Key_C));
    QVERIFY(shortcuts_->GetShortcut(KeyContext::PreviewMode, KeyAction::ToggleFirstPageSingle)
                .isEmpty());
    QCOMPARE(issues.size(), 2);
    const QString unknown = ShortcutsPage::IssueText(issues[0]);
    QVERIFY2(unknown.contains(QStringLiteral("global.no_such_action")), qPrintable(unknown));
    const QString taken = ShortcutsPage::IssueText(issues[1]);
    QVERIFY2(taken.contains(QStringLiteral("Preview Mode: Cover on Its Own")) &&
                 taken.contains(QStringLiteral("Global: Refresh")),
             qPrintable(taken));
    QVERIFY(ShortcutItem(dialog, QStringLiteral("Cover on Its Own"))->text(1).isEmpty());
}

void TestSettingsDialog::shortcuts_importArrays_saysWhatWasLeftOut()
{
    // M26: a key twice, more keys than three: said as what else is left out.
    SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"), shortcuts_.get());
    auto* page = dialog.findChild<ShortcutsPage*>();
    const QList<ShortcutLoadIssue> issues = page->Import(QJsonObject{
        {QStringLiteral("global"),
         QJsonObject{{QStringLiteral("refresh"),
                      QJsonArray{QStringLiteral("F6"), QStringLiteral("F6"), QStringLiteral("F7"),
                                 QStringLiteral("F8"), QStringLiteral("F9")}}}}});
    QCOMPARE(issues.size(), 2);
    const QString repeated = ShortcutsPage::IssueText(issues[0]);
    QVERIFY2(repeated.contains(QStringLiteral("global.refresh")) &&
                 repeated.contains(QStringLiteral("F6")),
             qPrintable(repeated));
    const QString too_many = ShortcutsPage::IssueText(issues[1]);
    QVERIFY2(too_many.contains(QStringLiteral("global.refresh")) &&
                 too_many.contains(QStringLiteral("F9")) && too_many.contains(u'3'),
             qPrintable(too_many));
}

void TestSettingsDialog::shortcuts_importEarlierVersion_convertedAndSaysOnlyWhatWasLeftOut()
{
    // M26.5 (設計重點 4.6, 4.7): a file of 1.1.0 (version 2), converted as
    // settings.json is, and saved as this version's. What was converted is
    // only in the log; what was left out is said, as in 1.1.0.
    const std::optional<QJsonObject> read = ReadShortcutFile(R"({
        "format": "tsuzuku-keyboard-shortcuts",
        "version": 2,
        "keyboard_shortcuts": {
            "preview_mode": {"next_image": ["Right", "N"], "zoom_in": ["Ctrl+=", "Z"]},
            "reading_mode": {"zoom_in": ["X", "Y", "W"]}
        }
    })");
    QVERIFY(read.has_value());
    SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"), shortcuts_.get());
    auto* page = dialog.findChild<ShortcutsPage*>();
    const QList<ShortcutLoadIssue> issues = page->Import(*read);
    QCOMPARE(
        shortcuts_->GetShortcuts(KeyContext::Global, KeyAction::ZoomIn),
        QKeySequence::listFromString(QStringLiteral("Ctrl+=; Z; X"), QKeySequence::PortableText));
    QCOMPARE(shortcuts_->GetShortcuts(KeyContext::PreviewMode, KeyAction::NextImage),
             QList{QKeySequence(Qt::Key_N)});
    QCOMPARE(shortcuts_->GetShortcut(KeyContext::PreviewMode, KeyAction::TurnPageRight),
             QKeySequence(Qt::Key_Right));
    QCOMPARE(settings_->GetKeyboardShortcuts(), shortcuts_->SaveToSettings());
    QCOMPARE(settings_->GetKeyboardShortcuts().value(QStringLiteral("version")).toInt(), 3);
    QVERIFY(std::any_of(issues.cbegin(), issues.cend(),
                        [](const ShortcutLoadIssue& issue) { return issue.IsNote(); }));
    const QStringList said = ShortcutsPage::IssueLines(issues);
    QCOMPARE(said.size(), 1);
    QVERIFY2(said[0].contains(QStringLiteral("global.zoom_in")) && said[0].contains(u'Y') &&
                 said[0].contains(u'W'),
             qPrintable(said[0]));
}

void TestSettingsDialog::shortcuts_folderKeys_globalForTheThreeModes()
{
    // M9.5: the next and previous folder in the thumbnail mode too, set
    // apart from the preview mode's before M26.5; global since, set once
    // for the three modes (設計重點 1.1), Alt+Down and Alt+Up (設計重點 3,
    // M26.5-02; Ctrl+Right and Ctrl+Left before).
    SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"), shortcuts_.get());
    const QTreeWidget* tree = Find<QTreeWidget>(dialog, "shortcutTree");
    const QTreeWidgetItem* global = tree->topLevelItem(0);
    QCOMPARE(global->text(0), QStringLiteral("Global"));
    const auto names = [](const QTreeWidgetItem* group) {
        QStringList actions;
        for (int i = 0; i < group->childCount(); ++i) {
            actions << group->child(i)->text(0);
        }
        return actions;
    };
    const QStringList actions = names(global);
    const qsizetype next = actions.indexOf(QStringLiteral("Next Folder"));
    const qsizetype previous = actions.indexOf(QStringLiteral("Previous Folder"));
    QVERIFY2(next >= 0 && previous >= 0, qPrintable(actions.join(u", ")));
    QCOMPARE(global->child(int(next))->text(1), Native(QKeySequence(Qt::ALT | Qt::Key_Down)));
    QCOMPARE(global->child(int(previous))->text(1), Native(QKeySequence(Qt::ALT | Qt::Key_Up)));
    for (int i = 1; i < tree->topLevelItemCount(); ++i) {
        QVERIFY2(!names(tree->topLevelItem(i)).contains(QStringLiteral("Next Folder")),
                 qPrintable(tree->topLevelItem(i)->text(0)));
    }
}

void TestSettingsDialog::shortcuts_columns_canBeResizedByHand()
{
    SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"), shortcuts_.get());
    CategoryList* tabs = Categories(dialog);
    for (int i = 0; i < tabs->CategoryCount(); ++i) {
        if (tabs->CategoryName(i) == QLatin1String("&Keyboard Shortcuts")) {
            tabs->SetCurrentCategory(i);
        }
    }
    dialog.show();
    QVERIFY(QTest::qWaitForWindowExposed(&dialog));
    const QTreeWidget* tree = Find<QTreeWidget>(dialog, "shortcutTree");
    QHeaderView* header = tree->header();
    // The line between the columns can be dragged (M6-03); the shortcuts
    // take the rest of the width.
    QCOMPARE(header->sectionResizeMode(0), QHeaderView::Interactive);
    QVERIFY(header->stretchLastSection());
    // At first wide enough for the names of the actions.
    QVERIFY(header->sectionSize(0) >=
            static_cast<const QAbstractItemView*>(tree)->sizeHintForColumn(0));
    const int total = header->sectionSize(0) + header->sectionSize(1);
    header->resizeSection(0, header->sectionSize(0) - 40);
    QCOMPARE(header->sectionSize(0) + header->sectionSize(1), total);
}

void TestSettingsDialog::shortcuts_recorded_isAppliedSavedAndSignalled()
{
    SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"), shortcuts_.get());
    QSignalSpy changed(&dialog, &SettingsDialog::SettingsChanged);
    SelectShortcut(dialog, QStringLiteral("Select All"));
    const QKeySequence sequence(Qt::CTRL | Qt::SHIFT | Qt::Key_A);
    Record(dialog, sequence);
    QCOMPARE(shortcuts_->GetShortcut(KeyContext::ThumbnailMode, KeyAction::SelectAll), sequence);
    QCOMPARE(settings_->GetKeyboardShortcuts(), shortcuts_->SaveToSettings());
    QVERIFY(!settings_->GetKeyboardShortcuts().isEmpty());
    QCOMPARE(changed.count(), 1);
    QTreeWidgetItem* item = ShortcutItem(dialog, QStringLiteral("Select All"));
    QCOMPARE(item->text(1), Native(sequence));
    QVERIFY(item->font(1).bold());  // not the default
}

void TestSettingsDialog::shortcuts_recorded_keepsEntriesThisVersionDoesNotKnow()
{
    // From a newer version: stays in settings.json when a shortcut changes.
    const QJsonObject future{{QStringLiteral("future_action"), QStringLiteral("Ctrl+F9")}};
    settings_->SetKeyboardShortcuts(QJsonObject{{QStringLiteral("global"), future}});
    shortcuts_->LoadFromSettings(settings_->GetKeyboardShortcuts());
    SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"), shortcuts_.get());
    SelectShortcut(dialog, QStringLiteral("Select All"));
    Record(dialog, QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_A));
    const QJsonObject saved = settings_->GetKeyboardShortcuts();
    QCOMPARE(saved.value(QStringLiteral("global")).toObject(), future);
    QCOMPARE(saved.value(QStringLiteral("thumbnail_mode"))
                 .toObject()
                 .value(QStringLiteral("select_all"))
                 .toString(),
             QStringLiteral("Ctrl+Shift+A"));
}

void TestSettingsDialog::shortcuts_conflict_isNotAppliedUntilReplaced()
{
    SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"), shortcuts_.get());
    SelectShortcut(dialog, QStringLiteral("Refresh"));
    Record(dialog, QKeySequence(Qt::Key_Delete));
    QCOMPARE(shortcuts_->GetShortcut(KeyContext::Global, KeyAction::Refresh),
             QKeySequence(Qt::Key_F5));
    const QLabel* conflict = Find<QLabel>(dialog, "shortcutConflict");
    QPushButton* replace = Find<QPushButton>(dialog, "shortcutReplace");
    QVERIFY(!conflict->isHidden() && !replace->isHidden());
    QVERIFY2(conflict->text().contains(QLatin1String("File Operations: Delete")),
             qPrintable(conflict->text()));
    replace->click();
    QCOMPARE(shortcuts_->GetShortcut(KeyContext::Global, KeyAction::Refresh),
             QKeySequence(Qt::Key_Delete));
    QVERIFY(shortcuts_->GetShortcut(KeyContext::Global, KeyAction::MoveToTrash).isEmpty());
    QVERIFY(ShortcutItem(dialog, QStringLiteral("Delete"))->text(1).isEmpty());
    QVERIFY(conflict->isHidden() && replace->isHidden());
}

void TestSettingsDialog::shortcuts_conflictWithALaterMode_namesIt()
{
    // R rotates in the preview mode: a global R would leave both dead there.
    SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"), shortcuts_.get());
    SelectShortcut(dialog, QStringLiteral("Refresh"));
    Record(dialog, QKeySequence(Qt::Key_R));
    const QLabel* conflict = Find<QLabel>(dialog, "shortcutConflict");
    QVERIFY2(conflict->text().contains(QLatin1String("Preview Mode: Rotate Right")),
             qPrintable(conflict->text()));
    QCOMPARE(shortcuts_->GetShortcut(KeyContext::Global, KeyAction::Refresh),
             QKeySequence(Qt::Key_F5));
}

void TestSettingsDialog::shortcuts_clearAndReset_removeAndRestore()
{
    SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"), shortcuts_.get());
    SelectShortcut(dialog, QStringLiteral("Refresh"));
    ClearButton(dialog, 1)->click();
    QVERIFY(shortcuts_->GetShortcut(KeyContext::Global, KeyAction::Refresh).isEmpty());
    QVERIFY(ShortcutItem(dialog, QStringLiteral("Refresh"))->text(1).isEmpty());
    QCOMPARE(settings_->GetKeyboardShortcuts(), shortcuts_->SaveToSettings());
    Find<QPushButton>(dialog, "shortcutReset")->click();
    QCOMPARE(shortcuts_->GetShortcut(KeyContext::Global, KeyAction::Refresh),
             QKeySequence(Qt::Key_F5));
    QVERIFY(settings_->GetKeyboardShortcuts().isEmpty());
}

void TestSettingsDialog::shortcuts_onlyAModifierPressed_keepsTheShortcut()
{
    // M23 (the owner): Shift alone in the field (Zhuyin's switch between
    // Chinese and English) cleared it, and a second later the action's
    // shortcut was removed and saved. A modifier alone records nothing.
    SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"), shortcuts_.get());
    SelectShortcut(dialog, QStringLiteral("Refresh"));
    QKeySequenceEdit* edit = KeyBox(dialog, 1);
    QSignalSpy finished(edit, &QKeySequenceEdit::editingFinished);
    QTest::keyPress(edit, Qt::Key_Shift);
    QTest::keyRelease(edit, Qt::Key_Shift);
    QVERIFY(finished.wait());  // a second after it is let go
    QCOMPARE(shortcuts_->GetShortcut(KeyContext::Global, KeyAction::Refresh),
             QKeySequence(Qt::Key_F5));
    QCOMPARE(edit->keySequence(), QKeySequence(Qt::Key_F5));
    QVERIFY(settings_->GetKeyboardShortcuts().isEmpty());
}

void TestSettingsDialog::shortcuts_focusLeftAfterAModifier_keepsTheShortcut()
{
    // M23: Alt, and the field left (Alt+Tab to another window): as above.
    SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"), shortcuts_.get());
    SelectShortcut(dialog, QStringLiteral("Refresh"));
    QKeySequenceEdit* edit = KeyBox(dialog, 1);
    QSignalSpy finished(edit, &QKeySequenceEdit::editingFinished);
    QTest::keyPress(edit, Qt::Key_Alt);
    QFocusEvent out(QEvent::FocusOut, Qt::ActiveWindowFocusReason);
    QApplication::sendEvent(edit, &out);
    QTest::keyRelease(edit, Qt::Key_Alt);
    QCOMPARE(finished.count(), 1);
    QCOMPARE(shortcuts_->GetShortcut(KeyContext::Global, KeyAction::Refresh),
             QKeySequence(Qt::Key_F5));
    QCOMPARE(edit->keySequence(), QKeySequence(Qt::Key_F5));
}

void TestSettingsDialog::shortcuts_chordImported_keptWhenItsFieldIsLeft()
{
    // M23: two keys one after the other (imported, the file edited), which
    // the field cannot show whole: only its first key was there, and leaving
    // the field bound that.
    const QKeySequence chord(Qt::CTRL | Qt::Key_K, Qt::CTRL | Qt::Key_B);
    QVERIFY(shortcuts_->SetShortcuts(KeyContext::Global, KeyAction::Refresh, {chord}));
    SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"), shortcuts_.get());
    SelectShortcut(dialog, QStringLiteral("Refresh"));
    QKeySequenceEdit* edit = KeyBox(dialog, 1);
    QFocusEvent out(QEvent::FocusOut, Qt::MouseFocusReason);
    QApplication::sendEvent(edit, &out);
    QCOMPARE(shortcuts_->GetShortcut(KeyContext::Global, KeyAction::Refresh), chord);
}

void TestSettingsDialog::shortcuts_resetAll_restoresTheDefaults()
{
    QVERIFY(shortcuts_->SetShortcuts(KeyContext::ThumbnailMode, KeyAction::SelectAll,
                                     {QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_A)}));
    SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"), shortcuts_.get());
    ShortcutsPageOf(dialog)->SetMessageBoxShown(AnswerYes);  // Reset All asks (R2-U137)
    Find<QPushButton>(dialog, "shortcutResetAll")->click();
    QCOMPARE(shortcuts_->GetShortcut(KeyContext::ThumbnailMode, KeyAction::SelectAll),
             QKeySequence(Qt::CTRL | Qt::Key_A));
    QVERIFY(settings_->GetKeyboardShortcuts().isEmpty());
    QCOMPARE(ShortcutItem(dialog, QStringLiteral("Select All"))->text(1),
             Native(QKeySequence(Qt::CTRL | Qt::Key_A)));
}

void TestSettingsDialog::shortcuts_resetAllWithChanges_asksFirst()
{
    // R2-U137 (M31.5): Reset All gave every shortcut its default back and
    // saved at once (Alt+A did it); Import asks first. Asked now, No keeping
    // them.
    const QKeySequence changed(Qt::CTRL | Qt::SHIFT | Qt::Key_A);
    QVERIFY(shortcuts_->SetShortcuts(KeyContext::ThumbnailMode, KeyAction::SelectAll, {changed}));
    SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"), shortcuts_.get());
    int asked = 0;
    int answer = QMessageBox::No;
    ShortcutsPageOf(dialog)->SetMessageBoxShown([&asked, &answer](QMessageBox& box) {
        ++asked;
        return box.icon() == QMessageBox::Question ? answer : int(QMessageBox::Ok);
    });
    Find<QPushButton>(dialog, "shortcutResetAll")->click();
    QCOMPARE(asked, 1);
    QCOMPARE(shortcuts_->GetShortcut(KeyContext::ThumbnailMode, KeyAction::SelectAll), changed);
    answer = QMessageBox::Yes;
    Find<QPushButton>(dialog, "shortcutResetAll")->click();
    QCOMPARE(asked, 2);
    QCOMPARE(shortcuts_->GetShortcut(KeyContext::ThumbnailMode, KeyAction::SelectAll),
             QKeySequence(Qt::CTRL | Qt::Key_A));
}

void TestSettingsDialog::shortcuts_resetAllWithoutChanges_asksNothing()
{
    // R2-U137 (M31.5): nothing to lose, nothing asked.
    SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"), shortcuts_.get());
    int asked = 0;
    ShortcutsPageOf(dialog)->SetMessageBoxShown([&asked](QMessageBox& /*box*/) {
        ++asked;
        return int(QMessageBox::Yes);
    });
    Find<QPushButton>(dialog, "shortcutResetAll")->click();
    QCOMPARE(asked, 0);
}

void TestSettingsDialog::shortcuts_restoreAll_asksOnce()
{
    // R2-U137 (M31.5): Restore All asks for every page; the shortcuts' Reset
    // All, which asks now too, is not asked again.
    QVERIFY(shortcuts_->SetShortcuts(KeyContext::ThumbnailMode, KeyAction::SelectAll,
                                     {QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_A)}));
    SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"), shortcuts_.get());
    dialog.SetRestoreAllQuestion([] { return true; });
    int asked = 0;
    ShortcutsPageOf(dialog)->SetMessageBoxShown([&asked](QMessageBox& /*box*/) {
        ++asked;
        return int(QMessageBox::Yes);
    });
    Find<QPushButton>(dialog, "restoreAllDefaults")->click();
    QCOMPARE(asked, 0);
    QCOMPARE(shortcuts_->GetShortcut(KeyContext::ThumbnailMode, KeyAction::SelectAll),
             QKeySequence(Qt::CTRL | Qt::Key_A));
}

void TestSettingsDialog::shortcuts_clearWhileReplaceWaits_keepsTheKey()
{
    // R2-U140 (M31.5): with a key waiting for Replace (another action has
    // it), Clear of its box removed the key the action had there too, which
    // the box no longer showed. Only the key waiting is given up.
    SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"), shortcuts_.get());
    SelectShortcut(dialog, QStringLiteral("Refresh"));
    Record(dialog, QKeySequence(Qt::Key_Delete));  // File Operations: Delete has it
    QPushButton* replace = Find<QPushButton>(dialog, "shortcutReplace");
    QVERIFY(!replace->isHidden());
    ClearButton(dialog, 1)->click();
    QVERIFY(replace->isHidden());
    QCOMPARE(shortcuts_->GetShortcut(KeyContext::Global, KeyAction::Refresh),
             QKeySequence(Qt::Key_F5));
    QCOMPARE(KeyBox(dialog, 1)->keySequence(), QKeySequence(Qt::Key_F5));
    QCOMPARE(shortcuts_->GetShortcut(KeyContext::Global, KeyAction::MoveToTrash),
             QKeySequence(Qt::Key_Delete));
}

void TestSettingsDialog::shortcuts_escapeInAKeyBox_keepsTheKeysAndLeaves()
{
    // R2-U141 (M31.5): Esc in a key box was recorded as the action's key and
    // saved: pressing it to give up changed the key. It leaves the box now,
    // the keys as they were, as Esc in the fields (M23-02); the settings
    // stay open.
    SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"), shortcuts_.get());
    ShowCategory(dialog, QStringLiteral("&Keyboard Shortcuts"));
    SelectShortcut(dialog, QStringLiteral("Refresh"));
    QKeySequenceEdit* edit = KeyBox(dialog, 1);
    edit->setFocus();
    QTRY_VERIFY(edit->hasFocus());
    QTest::keyClick(edit, Qt::Key_Escape);
    QCOMPARE(shortcuts_->GetShortcuts(KeyContext::Global, KeyAction::Refresh),
             QList<QKeySequence>({QKeySequence(Qt::Key_F5)}));
    QCOMPARE(edit->keySequence(), QKeySequence(Qt::Key_F5));
    QVERIFY(!edit->hasFocus());
    QVERIFY(dialog.isVisible());
}

void TestSettingsDialog::shortcuts_escapeWhileAKeyIsHeld_keepsTheKeys()
{
    // Esc while a key is still held down: the box records it at its press
    // and ends at its release, and leaving it ends the recording too: the
    // keys as they were, not that key (code review, M31.5).
    SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"), shortcuts_.get());
    ShowCategory(dialog, QStringLiteral("&Keyboard Shortcuts"));
    SelectShortcut(dialog, QStringLiteral("Refresh"));
    QKeySequenceEdit* edit = KeyBox(dialog, 1);
    edit->setFocus();
    QTRY_VERIFY(edit->hasFocus());
    const Qt::KeyboardModifiers held = Qt::ControlModifier | Qt::AltModifier | Qt::ShiftModifier;
    QTest::keyPress(edit, Qt::Key_J, held);
    QTest::keyClick(edit, Qt::Key_Escape);
    QTest::keyRelease(edit, Qt::Key_J, held);
    QCOMPARE(shortcuts_->GetShortcuts(KeyContext::Global, KeyAction::Refresh),
             QList<QKeySequence>({QKeySequence(Qt::Key_F5)}));
    QCOMPARE(edit->keySequence(), QKeySequence(Qt::Key_F5));
    QVERIFY(!edit->hasFocus());
}

void TestSettingsDialog::shortcuts_shiftTabInAKeyBox_leavesWithoutRecording()
{
    // M31.5: Qt ends the recording with Tab and Backtab, but Shift+Tab comes
    // as Backtab with Shift, which it recorded as a key. It leaves the box
    // backwards now, as Shift+Tab does elsewhere.
    SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"), shortcuts_.get());
    ShowCategory(dialog, QStringLiteral("&Keyboard Shortcuts"));
    SelectShortcut(dialog, QStringLiteral("Refresh"));
    QKeySequenceEdit* edit = KeyBox(dialog, 1);
    edit->setFocus();
    QTRY_VERIFY(edit->hasFocus());
    QTest::keyClick(edit, Qt::Key_Backtab, Qt::ShiftModifier);
    QCOMPARE(shortcuts_->GetShortcuts(KeyContext::Global, KeyAction::Refresh),
             QList<QKeySequence>({QKeySequence(Qt::Key_F5)}));
    QVERIFY(!edit->hasFocus());
}

void TestSettingsDialog::shortcuts_chordImported_keptWhenItsFieldIsLeftByTab()
{
    // ST-02 (M31.5): leaving a box with Tab counted as a key pressed, so the
    // first key of a chord imported (all the box can show) was bound, as
    // M23 had stopped for leaving it otherwise.
    const QKeySequence chord(Qt::CTRL | Qt::Key_K, Qt::CTRL | Qt::Key_B);
    QVERIFY(shortcuts_->SetShortcuts(KeyContext::Global, KeyAction::Refresh, {chord}));
    SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"), shortcuts_.get());
    ShowCategory(dialog, QStringLiteral("&Keyboard Shortcuts"));
    SelectShortcut(dialog, QStringLiteral("Refresh"));
    QKeySequenceEdit* edit = KeyBox(dialog, 1);
    edit->setFocus();
    QTRY_VERIFY(edit->hasFocus());
    QTest::keyClick(edit, Qt::Key_Tab);
    QVERIFY(!edit->hasFocus());
    QCOMPARE(shortcuts_->GetShortcut(KeyContext::Global, KeyAction::Refresh), chord);
}

void TestSettingsDialog::shortcuts_keyBoxes_tellHowToLeave()
{
    // ST-06, R2-U141 (M31.5): Tab and Esc leave a box and cannot be recorded
    // there; its tip says so, and how to get Tab back for the action that
    // has it by default.
    SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"), shortcuts_.get());
    for (int box = 1; box <= 3; ++box) {
        const QString tip = KeyBox(dialog, box)->toolTip();
        QVERIFY2(tip.contains(QLatin1String("Tab")) && tip.contains(QLatin1String("Esc")) &&
                     tip.contains(QLatin1String("Restore")),
                 qPrintable(tip));
    }
}

void TestSettingsDialog::shortcuts_keyBoxes_sayToPressAShortcut()
{
    // docs/milestones/M33-interface-languages.md, R4-U61: Qt's own hint of
    // the boxes, "Press shortcut", is 「點擊快速鍵」 in Qt's Traditional
    // Chinese, a click. Tsuzuku's translations have it too, searched before
    // Qt's (test_Application), and Qt asks for it each time a box is cleared
    // or set: the boxes show Tsuzuku's.
    const QList<std::pair<QString, QString>> languages{
        {QStringLiteral("zh_TW"), QStringLiteral("按下快速鍵")},
        {QStringLiteral("zh_CN"), QStringLiteral("按下快捷键")}};
    for (const auto& [language, hint] : languages) {
        QTranslator translator;
        QVERIFY(translator.load(QStringLiteral(":/i18n/tsuzuku_%1.qm").arg(language)));
        QCoreApplication::installTranslator(&translator);
        QStringList shown;
        {
            SettingsDialog dialog(*settings_, QStringLiteral("en"), shortcuts_.get());
            for (int box = 1; box <= 3; ++box) {
                const auto* line = KeyBox(dialog, box)->findChild<QLineEdit*>();
                shown << (line != nullptr ? line->placeholderText() : QString());
            }
            KeyBox(dialog, 1)->setKeySequence(QKeySequence(Qt::Key_F2));
            KeyBox(dialog, 1)->clear();
            const auto* line = KeyBox(dialog, 1)->findChild<QLineEdit*>();
            shown << (line != nullptr ? line->placeholderText() : QString());
        }
        QCoreApplication::removeTranslator(&translator);
        QCOMPARE(shown, QStringList(4, hint));
    }
}

void TestSettingsDialog::notes_fourthAnalysis_asTheDesign()
{
    // docs/milestones/M33-interface-languages.md, 設計重點 7 (R4-U63,
    // U76): the rows and notes rewritten, each on its page.
    SettingsDialog dialog(*settings_, QStringLiteral("en"));
    // No wider than the one before: the labels' column, and the dialog, stay
    // as wide in English.
    QCOMPARE(LabelOf(Find<QComboBox>(dialog, "animationTooSlowCombo")),
             QStringLiteral("&When frames cannot keep up:"));
    QStringList texts;
    for (const QLabel* label : dialog.findChildren<QLabel*>()) {
        texts << label->text();
    }
    for (const QString& note :
         {QStringLiteral("Animations whose frames do not all fit, when preparing them takes "
                         "longer than playing them."),
          QStringLiteral("The History menu shows the 10 most recent. If you lower this, older "
                         "entries are removed when you close Settings")}) {
        QVERIFY2(texts.contains(note), qPrintable(note));
    }
}

void TestSettingsDialog::shortcuts_importOfManyIssues_toldInAFewLines()
{
    // ST-10 (M31.5): what an import left out was said a line each, without
    // a limit: a file of thousands made a message box taller than the
    // screen. The first ones now, and how many more (all in the log).
    QJsonObject actions;
    for (int i = 0; i < 200; ++i) {
        actions[QStringLiteral("no_such_action_%1").arg(i)] = QStringLiteral("F1");
    }
    QTemporaryDir dir;
    const QString path = dir.filePath(QStringLiteral("many.json"));
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write(WriteShortcutFile(
        QJsonObject{{QStringLiteral("version"), KeyboardShortcutManager::kVersion},
                    {QStringLiteral("global"), actions}}));
    file.close();
    SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"), shortcuts_.get());
    QString told;
    ShortcutsPageOf(dialog)->SetMessageBoxShown([&told](QMessageBox& box) {
        if (box.icon() == QMessageBox::Question) {
            return int(QMessageBox::Yes);
        }
        told = box.text();
        return int(QMessageBox::Ok);
    });
    ShortcutsPageOf(dialog)->ImportFrom(path);
    QVERIFY(!told.isEmpty());
    QVERIFY2(told.count(u'\n') <= 25, qPrintable(QString::number(told.count(u'\n'))));
    QVERIFY2(told.contains(QLatin1String("180")), qPrintable(told.right(200)));
}

void TestSettingsDialog::shortcuts_namesLikeHtml_shownAsWritten()
{
    // M31.5 (R2-B01 of M31, not done here): the import's and export's
    // messages have the file's name or path, which can look like HTML: shown
    // as written, not as rich text.
    QTemporaryDir dir;
    SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"), shortcuts_.get());
    QList<Qt::TextFormat> formats;
    ShortcutsPageOf(dialog)->SetMessageBoxShown([&formats](QMessageBox& box) {
        formats << box.textFormat();
        return int(QMessageBox::Ok);
    });
    ShortcutsPageOf(dialog)->ImportFrom(dir.filePath(QStringLiteral("<b>x</b>.json")));
    ShortcutsPageOf(dialog)->ExportAs(dir.filePath(QStringLiteral("<b>x</b>/a.json")));
    QCOMPARE(formats, QList<Qt::TextFormat>({Qt::PlainText, Qt::PlainText}));
}

void TestSettingsDialog::shortcuts_exportedWithoutASuffix_getsJson()
{
    // A name typed without ".json" in a save dialog that does not add it
    // (Linux): added, so that importing finds it; not when a file of that
    // name is there, which it would replace unasked (M31.5, R2-P27).
    QTemporaryDir dir;
    SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"), shortcuts_.get());
    ShortcutsPageOf(dialog)->ExportAs(dir.filePath(QStringLiteral("按鍵")));
    QVERIFY(QFileInfo::exists(dir.filePath(QStringLiteral("按鍵.json"))));
    QVERIFY(!QFileInfo::exists(dir.filePath(QStringLiteral("按鍵"))));
    QFile other(dir.filePath(QStringLiteral("其他.json")));
    QVERIFY(other.open(QIODevice::WriteOnly));
    other.write("old");
    other.close();
    ShortcutsPageOf(dialog)->ExportAs(dir.filePath(QStringLiteral("其他")));
    QVERIFY(QFileInfo::exists(dir.filePath(QStringLiteral("其他"))));
    QCOMPARE(QFileInfo(dir.filePath(QStringLiteral("其他.json"))).size(), qint64(3));
}

void TestSettingsDialog::shortcuts_shortDialog_scrollsAsAWhole()
{
    // R2-U139 (M31.5): the shortcuts tab was the one page without a scroll
    // area: at the largest fonts on a short screen its list was squeezed to
    // a few lines. It scrolls as a whole now, its list at least six lines
    // tall.
    SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"), shortcuts_.get());
    ShowCategory(dialog, QStringLiteral("&Keyboard Shortcuts"));
    const QScrollArea* scroll = nullptr;
    for (QWidget* each = ShortcutsPageOf(dialog); each != nullptr && scroll == nullptr;
         each = each->parentWidget()) {
        scroll = qobject_cast<QScrollArea*>(each);
    }
    QVERIFY(scroll != nullptr);
    const QTreeWidget* tree = Find<QTreeWidget>(dialog, "shortcutTree");
    QVERIFY2(tree->minimumHeight() >= 6 * tree->fontMetrics().height(),
             qPrintable(QString::number(tree->minimumHeight())));
}

void TestSettingsDialog::shortcuts_keyBoxes_showTheKeysInOrder()
{
    // M26 (設計重點 6.3, 圖 1): a box for each key of the selected action, the
    // first the one menus show; a box without a key has nothing to clear.
    // Three keys (zooming in had them by default before M26.5).
    QVERIFY(
        shortcuts_->SetShortcuts(KeyContext::Global, KeyAction::ZoomIn,
                                 {QKeySequence(Qt::CTRL | Qt::Key_Equal),
                                  QKeySequence(Qt::CTRL | Qt::Key_Plus), QKeySequence(Qt::Key_Z)}));
    SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"), shortcuts_.get());
    for (int box = 1; box <= 3; ++box) {
        QVERIFY(!KeyBox(dialog, box)->isEnabled());  // no action chosen
        QVERIFY(!ClearButton(dialog, box)->isEnabled());
    }
    SelectShortcut(dialog, QStringLiteral("Zoom In"));
    QCOMPARE(BoxKeys(dialog), (QStringList{QStringLiteral("Ctrl+="), QStringLiteral("Ctrl++"),
                                           QStringLiteral("Z")}));
    for (int box = 1; box <= 3; ++box) {
        QVERIFY(KeyBox(dialog, box)->isEnabled());
        QVERIFY(ClearButton(dialog, box)->isEnabled());
    }
    // Two keys by default (the next page had them before M26.5).
    SelectShortcut(dialog, QStringLiteral("Toggle Full Screen"));
    QCOMPARE(BoxKeys(dialog),
             (QStringList{QStringLiteral("F11"), QStringLiteral("Alt+Return"), QString()}));
    QVERIFY(ClearButton(dialog, 2)->isEnabled());
    QVERIFY(!ClearButton(dialog, 3)->isEnabled());
    QVERIFY(KeyBox(dialog, 3)->isEnabled());                      // to add a key
    SelectShortcut(dialog, QStringLiteral("Type In the Scale"));  // none
    QCOMPARE(BoxKeys(dialog), (QStringList{QString(), QString(), QString()}));
    QVERIFY(KeyBox(dialog, 1)->isEnabled());
    QVERIFY(!ClearButton(dialog, 1)->isEnabled());
}

void TestSettingsDialog::shortcuts_recordedInAnEmptyBox_addedAfterTheOthers()
{
    // M26: the action's keys stay in order, without a gap.
    SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"), shortcuts_.get());
    QSignalSpy changed(&dialog, &SettingsDialog::SettingsChanged);
    SelectShortcut(dialog, QStringLiteral("Refresh"));
    Record(dialog, QKeySequence(Qt::Key_F6), 3);
    QCOMPARE(shortcuts_->GetShortcuts(KeyContext::Global, KeyAction::Refresh),
             (QList<QKeySequence>{QKeySequence(Qt::Key_F5), QKeySequence(Qt::Key_F6)}));
    QCOMPARE(BoxKeys(dialog), (QStringList{QStringLiteral("F5"), QStringLiteral("F6"), QString()}));
    QVERIFY(ClearButton(dialog, 2)->isEnabled());
    QTreeWidgetItem* item = ShortcutItem(dialog, QStringLiteral("Refresh"));
    QCOMPARE(item->text(1), QStringLiteral("%1, %2").arg(Native(QKeySequence(Qt::Key_F5)),
                                                         Native(QKeySequence(Qt::Key_F6))));
    QVERIFY(item->font(1).bold());  // not the default
    QCOMPARE(settings_->GetKeyboardShortcuts(), shortcuts_->SaveToSettings());
    QCOMPARE(changed.count(), 1);
}

void TestSettingsDialog::shortcuts_recordedOverAKey_replacesOnlyIt()
{
    // Of an action with two keys by default (the next page before M26.5).
    SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"), shortcuts_.get());
    SelectShortcut(dialog, QStringLiteral("Toggle Full Screen"));
    Record(dialog, QKeySequence(Qt::Key_N), 1);
    QCOMPARE(
        shortcuts_->GetShortcuts(KeyContext::Global, KeyAction::ToggleFullscreen),
        (QList<QKeySequence>{QKeySequence(Qt::Key_N), QKeySequence(Qt::ALT | Qt::Key_Return)}));
    QCOMPARE(BoxKeys(dialog),
             (QStringList{QStringLiteral("N"), QStringLiteral("Alt+Return"), QString()}));
    Record(dialog, QKeySequence(Qt::Key_J), 2);
    QCOMPARE(shortcuts_->GetShortcuts(KeyContext::Global, KeyAction::ToggleFullscreen),
             (QList<QKeySequence>{QKeySequence(Qt::Key_N), QKeySequence(Qt::Key_J)}));
    QCOMPARE(settings_->GetKeyboardShortcuts(), shortcuts_->SaveToSettings());
}

void TestSettingsDialog::shortcuts_recordedKeyTheActionHas_changesNothing()
{
    // A key the action has in another box: two of them would be one key
    // twice (M26, 實作時的決定). Said, without Replace. An action with two
    // keys by default (the next page before M26.5).
    SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"), shortcuts_.get());
    QSignalSpy changed(&dialog, &SettingsDialog::SettingsChanged);
    const QList<QKeySequence> defaults{QKeySequence(Qt::Key_F11),
                                       QKeySequence(Qt::ALT | Qt::Key_Return)};
    SelectShortcut(dialog, QStringLiteral("Toggle Full Screen"));
    Record(dialog, QKeySequence(Qt::ALT | Qt::Key_Return), 1);
    QCOMPARE(shortcuts_->GetShortcuts(KeyContext::Global, KeyAction::ToggleFullscreen), defaults);
    QCOMPARE(BoxKeys(dialog),
             (QStringList{QStringLiteral("F11"), QStringLiteral("Alt+Return"), QString()}));
    const QLabel* conflict = Find<QLabel>(dialog, "shortcutConflict");
    QVERIFY(!conflict->isHidden());
    QCOMPARE(conflict->text(), QStringLiteral("%1 is already used for this action.")
                                   .arg(Native(QKeySequence(Qt::ALT | Qt::Key_Return))));
    QVERIFY(Find<QPushButton>(dialog, "shortcutReplace")->isHidden());
    QCOMPARE(changed.count(), 0);
    Record(dialog, QKeySequence(Qt::Key_F11), 1);  // its own key again
    QVERIFY(conflict->isHidden());
    QCOMPARE(changed.count(), 0);
}

void TestSettingsDialog::shortcuts_clearOneBox_removesOnlyItsKey()
{
    // M26: the keys after it move up. Three keys (zooming in had them by
    // default before M26.5).
    QVERIFY(
        shortcuts_->SetShortcuts(KeyContext::Global, KeyAction::ZoomIn,
                                 {QKeySequence(Qt::CTRL | Qt::Key_Equal),
                                  QKeySequence(Qt::CTRL | Qt::Key_Plus), QKeySequence(Qt::Key_Z)}));
    SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"), shortcuts_.get());
    QSignalSpy changed(&dialog, &SettingsDialog::SettingsChanged);
    SelectShortcut(dialog, QStringLiteral("Zoom In"));
    ClearButton(dialog, 2)->click();
    QCOMPARE(
        shortcuts_->GetShortcuts(KeyContext::Global, KeyAction::ZoomIn),
        (QList<QKeySequence>{QKeySequence(Qt::CTRL | Qt::Key_Equal), QKeySequence(Qt::Key_Z)}));
    QCOMPARE(BoxKeys(dialog),
             (QStringList{QStringLiteral("Ctrl+="), QStringLiteral("Z"), QString()}));
    QVERIFY(!ClearButton(dialog, 3)->isEnabled());
    ClearButton(dialog, 1)->click();
    QCOMPARE(shortcuts_->GetShortcuts(KeyContext::Global, KeyAction::ZoomIn),
             (QList<QKeySequence>{QKeySequence(Qt::Key_Z)}));
    QCOMPARE(settings_->GetKeyboardShortcuts(), shortcuts_->SaveToSettings());
    QCOMPARE(changed.count(), 2);
}

void TestSettingsDialog::shortcuts_reset_restoresEveryDefaultKey()
{
    // M26 (設計重點 6.3): all the action's keys, not only its first. An
    // action with two keys by default (the next page before M26.5).
    SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"), shortcuts_.get());
    SelectShortcut(dialog, QStringLiteral("Toggle Full Screen"));
    Record(dialog, QKeySequence(Qt::Key_N), 3);
    ClearButton(dialog, 1)->click();
    QCOMPARE(
        shortcuts_->GetShortcuts(KeyContext::Global, KeyAction::ToggleFullscreen),
        (QList<QKeySequence>{QKeySequence(Qt::ALT | Qt::Key_Return), QKeySequence(Qt::Key_N)}));
    Find<QPushButton>(dialog, "shortcutReset")->click();
    QCOMPARE(
        shortcuts_->GetShortcuts(KeyContext::Global, KeyAction::ToggleFullscreen),
        (QList<QKeySequence>{QKeySequence(Qt::Key_F11), QKeySequence(Qt::ALT | Qt::Key_Return)}));
    QCOMPARE(BoxKeys(dialog),
             (QStringList{QStringLiteral("F11"), QStringLiteral("Alt+Return"), QString()}));
    QVERIFY(settings_->GetKeyboardShortcuts().isEmpty());
    QVERIFY(!ShortcutItem(dialog, QStringLiteral("Toggle Full Screen"))->font(1).bold());
}

void TestSettingsDialog::shortcuts_conflictAndReset_replaceTakesOnlyThatKey()
{
    // M26 (設計重點 6.3): Replace takes the key from the other action, which
    // keeps its others; so does Reset, a default key taken elsewhere since.
    // The other action with two keys by default (the preview mode's next
    // page before M26.5).
    SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"), shortcuts_.get());
    const QLabel* conflict = Find<QLabel>(dialog, "shortcutConflict");
    QPushButton* replace = Find<QPushButton>(dialog, "shortcutReplace");
    const QKeySequence alt_return(Qt::ALT | Qt::Key_Return);
    SelectShortcut(dialog, QStringLiteral("Refresh"));  // F5
    Record(dialog, alt_return, 2);
    QVERIFY(!conflict->isHidden() && !replace->isHidden());
    QCOMPARE(conflict->text(),
             QStringLiteral("%1 is already used for “Global: Toggle Full Screen”. Replace takes "
                            "it from there.")
                 .arg(Native(alt_return)));
    QCOMPARE(BoxKeys(dialog),  // waiting for Replace
             (QStringList{QStringLiteral("F5"), QStringLiteral("Alt+Return"), QString()}));
    QCOMPARE(shortcuts_->GetShortcuts(KeyContext::Global, KeyAction::Refresh),
             (QList<QKeySequence>{QKeySequence(Qt::Key_F5)}));
    replace->click();
    QCOMPARE(shortcuts_->GetShortcuts(KeyContext::Global, KeyAction::Refresh),
             (QList<QKeySequence>{QKeySequence(Qt::Key_F5), alt_return}));
    QCOMPARE(shortcuts_->GetShortcuts(KeyContext::Global, KeyAction::ToggleFullscreen),
             (QList<QKeySequence>{QKeySequence(Qt::Key_F11)}));
    QCOMPARE(ShortcutItem(dialog, QStringLiteral("Toggle Full Screen"))->text(1),
             Native(QKeySequence(Qt::Key_F11)));
    QVERIFY(conflict->isHidden() && replace->isHidden());

    SelectShortcut(dialog, QStringLiteral("Toggle Full Screen"));
    Find<QPushButton>(dialog, "shortcutReset")->click();
    QVERIFY(!conflict->isHidden() && !replace->isHidden());
    QCOMPARE(conflict->text(),
             QStringLiteral("%1 is already used for “Global: Refresh”. Replace takes it from "
                            "there.")
                 .arg(Native(alt_return)));
    QCOMPARE(BoxKeys(dialog),
             (QStringList{QStringLiteral("F11"), QStringLiteral("Alt+Return"), QString()}));
    QCOMPARE(shortcuts_->GetShortcuts(KeyContext::Global, KeyAction::ToggleFullscreen),
             (QList<QKeySequence>{QKeySequence(Qt::Key_F11)}));
    replace->click();
    QCOMPARE(shortcuts_->GetShortcuts(KeyContext::Global, KeyAction::ToggleFullscreen),
             (QList<QKeySequence>{QKeySequence(Qt::Key_F11), alt_return}));
    QCOMPARE(shortcuts_->GetShortcuts(KeyContext::Global, KeyAction::Refresh),
             (QList<QKeySequence>{QKeySequence(Qt::Key_F5)}));
    QVERIFY(settings_->GetKeyboardShortcuts().isEmpty());  // the defaults again
}

void TestSettingsDialog::shortcuts_conflictWaiting_anotherKeyRecorded_dropsIt()
{
    // A key recorded while another waits for Replace: the one waiting is
    // given up, its box shows the action's key again.
    SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"), shortcuts_.get());
    SelectShortcut(dialog, QStringLiteral("Refresh"));
    Record(dialog, QKeySequence(Qt::Key_Delete), 2);
    QVERIFY(!Find<QPushButton>(dialog, "shortcutReplace")->isHidden());
    Record(dialog, QKeySequence(Qt::Key_F6), 3);
    QVERIFY(Find<QPushButton>(dialog, "shortcutReplace")->isHidden());
    QVERIFY(Find<QLabel>(dialog, "shortcutConflict")->isHidden());
    QCOMPARE(shortcuts_->GetShortcuts(KeyContext::Global, KeyAction::Refresh),
             (QList<QKeySequence>{QKeySequence(Qt::Key_F5), QKeySequence(Qt::Key_F6)}));
    QCOMPARE(BoxKeys(dialog), (QStringList{QStringLiteral("F5"), QStringLiteral("F6"), QString()}));
    QCOMPARE(shortcuts_->GetShortcuts(KeyContext::Global, KeyAction::MoveToTrash),
             (QList<QKeySequence>{QKeySequence(Qt::Key_Delete)}));
}

void TestSettingsDialog::shortcuts_exportThenImport_severalKeys_theSame()
{
    // M26: an action's keys, all of them, in their order.
    const QList<QKeySequence> next{QKeySequence(Qt::Key_PageDown), QKeySequence(Qt::Key_N),
                                   QKeySequence(Qt::Key_J)};
    const QList<QKeySequence> refresh{QKeySequence(Qt::Key_F6), QKeySequence(Qt::Key_F5)};
    QVERIFY(shortcuts_->SetShortcuts(KeyContext::PreviewMode, KeyAction::NextImage, next));
    QVERIFY(shortcuts_->SetShortcuts(KeyContext::Global, KeyAction::Refresh, refresh));
    SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"), shortcuts_.get());
    auto* page = dialog.findChild<ShortcutsPage*>();
    QVERIFY(page != nullptr);
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("shortcuts.json"));
    QString error;
    QVERIFY2(page->ExportTo(path, &error), qPrintable(error));

    SelectShortcut(dialog, QStringLiteral("Refresh"));
    ShortcutsPageOf(dialog)->SetMessageBoxShown(AnswerYes);  // Reset All asks (R2-U137)
    Find<QPushButton>(dialog, "shortcutResetAll")->click();
    QCOMPARE(BoxKeys(dialog), (QStringList{QStringLiteral("F5"), QString(), QString()}));
    QFile file(path);
    QVERIFY(file.open(QIODevice::ReadOnly));
    const std::optional<QJsonObject> read = ReadShortcutFile(file.readAll());
    QVERIFY(read.has_value());
    QVERIFY(page->Import(*read).isEmpty());
    QCOMPARE(shortcuts_->GetShortcuts(KeyContext::PreviewMode, KeyAction::NextImage), next);
    QCOMPARE(shortcuts_->GetShortcuts(KeyContext::Global, KeyAction::Refresh), refresh);
    QCOMPARE(BoxKeys(dialog), (QStringList{QStringLiteral("F6"), QStringLiteral("F5"), QString()}));
    QCOMPARE(settings_->GetKeyboardShortcuts(), shortcuts_->SaveToSettings());
    SelectShortcut(dialog, QStringLiteral("Next Page"));
    QCOMPARE(BoxKeys(dialog),
             (QStringList{QStringLiteral("PgDown"), QStringLiteral("N"), QStringLiteral("J")}));
}

void TestSettingsDialog::shortcuts_keypadKey_recordedWithoutTheKeypad()
{
    // As Windows gives the key box the keypad's keys (M26, 實作時的決定):
    // without "keypad", so that they are those of both keyboards, as the
    // defaults are. The thumbnail mode's action, no + there.
    SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"), shortcuts_.get());
    SelectShortcut(dialog, QStringLiteral("Select All"));
    QKeySequenceEdit* box = KeyBox(dialog, 2);
    QSignalSpy finished(box, &QKeySequenceEdit::editingFinished);
    QTest::keyClick(box, Qt::Key_Plus, Qt::KeypadModifier);
    QTRY_COMPARE(finished.count(), 1);  // at once: one key is all a box takes
    QCOMPARE(shortcuts_->GetShortcuts(KeyContext::ThumbnailMode, KeyAction::SelectAll),
             (QList<QKeySequence>{QKeySequence(Qt::CTRL | Qt::Key_A), QKeySequence(Qt::Key_Plus)}));
}

void TestSettingsDialog::shortcuts_keypadEnter_recordedAsTheMainOne()
{
    // M26-01 (the owner): the two Enter keys are one in the shortcuts, so the
    // keypad's is recorded as the main one, Return; full screen has it.
    SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"), shortcuts_.get());
    QSignalSpy changed(&dialog, &SettingsDialog::SettingsChanged);
    SelectShortcut(dialog, QStringLiteral("Toggle Full Screen"));
    QKeySequenceEdit* box = KeyBox(dialog, 3);
    QSignalSpy finished(box, &QKeySequenceEdit::editingFinished);
    QTest::keyClick(box, Qt::Key_Enter, Qt::AltModifier | Qt::KeypadModifier);
    QTRY_COMPARE(finished.count(), 1);
    QCOMPARE(BoxKeys(dialog),
             (QStringList{QStringLiteral("F11"), QStringLiteral("Alt+Return"), QString()}));
    const QLabel* conflict = Find<QLabel>(dialog, "shortcutConflict");
    QVERIFY(!conflict->isHidden());
    QCOMPARE(conflict->text(), QStringLiteral("%1 is already used for this action.")
                                   .arg(Native(QKeySequence(Qt::ALT | Qt::Key_Return))));
    QCOMPARE(changed.count(), 0);
    // Another key with it.
    QTest::keyClick(box, Qt::Key_Enter, Qt::ControlModifier | Qt::KeypadModifier);
    QTRY_COMPARE(finished.count(), 2);
    QCOMPARE(shortcuts_->GetShortcuts(KeyContext::Global, KeyAction::ToggleFullscreen),
             (QList<QKeySequence>{QKeySequence(Qt::Key_F11), QKeySequence(Qt::ALT | Qt::Key_Return),
                                  QKeySequence(Qt::CTRL | Qt::Key_Return)}));
    QCOMPARE(BoxKeys(dialog), (QStringList{QStringLiteral("F11"), QStringLiteral("Alt+Return"),
                                           QStringLiteral("Ctrl+Return")}));
    QCOMPARE(changed.count(), 1);
}

void TestSettingsDialog::shortcuts_namesInChinese_aScreenAndALittleApart()
{
    // M26-06 (the owner): Space's actions scroll a screen, not a page ("一
    // 頁"); ↓'s and ↑'s a little. In English Page Down and Page Up, as the
    // keys.
    QTranslator translator;
    QVERIFY(translator.load(QStringLiteral(":/i18n/tsuzuku_zh_TW.qm")));
    QCoreApplication::installTranslator(&translator);
    QStringList names;
    for (const KeyContext mode : {KeyContext::PreviewMode, KeyContext::ReadingMode}) {
        for (const KeyAction action :
             {KeyAction::PageDown, KeyAction::PageUp, KeyAction::ScrollDown, KeyAction::ScrollUp}) {
            names << ShortcutsPage::ActionText(mode, action);
        }
    }
    QCoreApplication::removeTranslator(&translator);
    const QStringList each{QStringLiteral("向下捲動一個畫面"), QStringLiteral("向上捲動一個畫面"),
                           QStringLiteral("向下捲動"), QStringLiteral("向上捲動")};
    QCOMPARE(names, each + each);
    QCOMPARE(ShortcutsPage::ActionText(KeyContext::PreviewMode, KeyAction::PageDown),
             QStringLiteral("Page Down"));
}

void TestSettingsDialog::shortcuts_onlyAModifierInAnEmptyBox_addsNothing()
{
    // M23's Shift alone, in a box without a key (M26).
    SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"), shortcuts_.get());
    SelectShortcut(dialog, QStringLiteral("Refresh"));
    QKeySequenceEdit* box = KeyBox(dialog, 3);
    QSignalSpy finished(box, &QKeySequenceEdit::editingFinished);
    QTest::keyPress(box, Qt::Key_Shift);
    QTest::keyRelease(box, Qt::Key_Shift);
    QVERIFY(finished.wait());  // a second after it is let go
    QCOMPARE(shortcuts_->GetShortcuts(KeyContext::Global, KeyAction::Refresh),
             (QList<QKeySequence>{QKeySequence(Qt::Key_F5)}));
    QCOMPARE(BoxKeys(dialog), (QStringList{QStringLiteral("F5"), QString(), QString()}));
    QVERIFY(settings_->GetKeyboardShortcuts().isEmpty());
}

void TestSettingsDialog::shortcuts_showAll_notPressedEachTimeTheDialogOpens()
{
    // 圖 1, 2: beside the search, on the right ("Advanced" is a tab's name).
    // Pressed or not is no setting: not pressed each time the settings open.
    {
        SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"), shortcuts_.get());
        ShowCategory(dialog, QStringLiteral("&Keyboard Shortcuts"));
        QSignalSpy changed(&dialog, &SettingsDialog::SettingsChanged);
        QPushButton* show_all = Find<QPushButton>(dialog, "shortcutShowAll");
        QVERIFY(show_all != nullptr);
        QCOMPARE(show_all->text(), QStringLiteral("S&how All"));
        QVERIFY(show_all->isCheckable());
        QVERIFY(!show_all->isChecked());
        const QRect search = Find<QLineEdit>(dialog, "shortcutSearch")->geometry();
        QVERIFY(show_all->geometry().left() > search.right());
        QVERIFY(qAbs(show_all->geometry().center().y() - search.center().y()) <= 1);
        QVERIFY(ShortcutItem(dialog, QStringLiteral("Cut"))->isHidden());
        show_all->click();
        QVERIFY(show_all->isChecked());
        QVERIFY(!ShortcutItem(dialog, QStringLiteral("Cut"))->isHidden());
        QCOMPARE(changed.count(), 0);
    }
    SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"), shortcuts_.get());
    QPushButton* show_all = Find<QPushButton>(dialog, "shortcutShowAll");
    QVERIFY(show_all != nullptr);
    QVERIFY(!show_all->isChecked());
    QVERIFY(ShortcutItem(dialog, QStringLiteral("Cut"))->isHidden());
}

void TestSettingsDialog::shortcuts_showAll_namesFitTheColumnSizedBefore()
{
    // The names' column is sized as the page is first shown (M6-03), Show
    // All not pressed: wide enough for the names it lists too (M26.5).
    SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"), shortcuts_.get());
    ShowCategory(dialog, QStringLiteral("&Keyboard Shortcuts"));
    const QTreeWidget* tree = Find<QTreeWidget>(dialog, "shortcutTree");
    const int width = tree->header()->sectionSize(0);
    QPushButton* show_all = Find<QPushButton>(dialog, "shortcutShowAll");
    QVERIFY(show_all != nullptr);
    show_all->click();
    const int needed = static_cast<const QAbstractItemView*>(tree)->sizeHintForColumn(0);
    QVERIFY2(width >= needed, qPrintable(QStringLiteral("%1 < %2").arg(width).arg(needed)));
}

void TestSettingsDialog::shortcuts_search_findsTheActionsListedOnlyWithShowAll()
{
    // 圖 1, 1: every action is searched, Show All pressed or not; cleared,
    // the list as before. The action selected, hidden again, is no longer
    // (M15).
    SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"), shortcuts_.get());
    auto* search = Find<QLineEdit>(dialog, "shortcutSearch");
    QTreeWidget* tree = Find<QTreeWidget>(dialog, "shortcutTree");
    const QStringList basic = ShownShortcuts(dialog);
    QCOMPARE(basic.size(), 32);  // M28.5 the folder tree
    search->setText(Native(QKeySequence(Qt::CTRL | Qt::Key_X)).toLower());
    QCOMPARE(ShownShortcuts(dialog), (QStringList{QStringLiteral("File Operations: Cut")}));
    QTreeWidgetItem* cut = ShortcutItem(dialog, QStringLiteral("Cut"));
    tree->setCurrentItem(cut);
    QCOMPARE(tree->currentItem(), cut);
    search->clear();
    QCOMPARE(ShownShortcuts(dialog), basic);
    QVERIFY(cut->isHidden());
    QVERIFY(tree->currentItem() == nullptr);
    // A group's name, all of it (M15).
    search->setText(QStringLiteral("Bookmarks"));
    QCOMPARE(ShownShortcuts(dialog),
             (QStringList{QStringLiteral("Bookmarks: Bookmarks Bar"),
                          QStringLiteral("Bookmarks: Bookmark This Location"),
                          QStringLiteral("Bookmarks: Bookmark Manager")}));
    QPushButton* show_all = Find<QPushButton>(dialog, "shortcutShowAll");
    QVERIFY(show_all != nullptr && !show_all->isChecked());
}

void TestSettingsDialog::shortcuts_keysChangedThenShowAll_theChangedOneStays()
{
    // The action whose keys were changed while selected stays listed (M15)
    // until the search is cleared or Show All released (M26.5): pressing
    // Show All keeps it too (M26.5 code review: it was hidden).
    SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"), shortcuts_.get());
    auto* search = Find<QLineEdit>(dialog, "shortcutSearch");
    const QTreeWidget* tree = Find<QTreeWidget>(dialog, "shortcutTree");
    QPushButton* show_all = Find<QPushButton>(dialog, "shortcutShowAll");
    QVERIFY(show_all != nullptr && !show_all->isChecked());
    QTreeWidgetItem* refresh = ShortcutItem(dialog, QStringLiteral("Refresh"));
    search->setText(Native(QKeySequence(Qt::Key_F5)));
    SelectShortcut(dialog, refresh);
    Record(dialog, QKeySequence(Qt::Key_F7));
    QVERIFY(!refresh->isHidden());
    show_all->click();
    QVERIFY(!refresh->isHidden());
    QVERIFY(!refresh->parent()->isHidden());
    QCOMPARE(tree->currentItem(), refresh);
    show_all->click();  // released: hidden, as when the search is cleared
    QVERIFY(refresh->isHidden());
    QVERIFY(tree->currentItem() == nullptr);
}

void TestSettingsDialog::shortcuts_readingMode_firstAndLastPageAsInTheMenus()
{
    // 設計重點 1.3: the reading mode's scrolling to the top and to the
    // bottom named as its menu names them, 第一頁 and 最後一頁; settings.json
    // names them as before.
    QTranslator translator;
    QVERIFY(translator.load(QStringLiteral(":/i18n/tsuzuku_zh_TW.qm")));
    QCoreApplication::installTranslator(&translator);
    const QStringList chinese{
        ShortcutsPage::ActionText(KeyContext::ReadingMode, KeyAction::ScrollToTop),
        ShortcutsPage::ActionText(KeyContext::ReadingMode, KeyAction::ScrollToBottom)};
    QCoreApplication::removeTranslator(&translator);
    QCOMPARE(chinese, (QStringList{QStringLiteral("第一頁"), QStringLiteral("最後一頁")}));

    SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"), shortcuts_.get());
    const QTreeWidgetItem* last =
        ShortcutItemIn(dialog, QStringLiteral("Reading Mode"), QStringLiteral("Last Page"));
    QVERIFY(last != nullptr);
    QCOMPARE(last->text(1), Native(QKeySequence(Qt::Key_End)));
    QTreeWidgetItem* first =
        ShortcutItemIn(dialog, QStringLiteral("Reading Mode"), QStringLiteral("First Page"));
    QVERIFY(first != nullptr);
    SelectShortcut(dialog, first);
    Record(dialog, QKeySequence(Qt::Key_F9));
    QCOMPARE(shortcuts_->GetShortcuts(KeyContext::ReadingMode, KeyAction::ScrollToTop),
             (QList<QKeySequence>{QKeySequence(Qt::Key_F9)}));
    QCOMPARE(settings_->GetKeyboardShortcuts()
                 .value(QStringLiteral("reading_mode"))
                 .toObject()
                 .value(QStringLiteral("scroll_to_top"))
                 .toString(),
             QStringLiteral("F9"));
    QCOMPARE(shortcuts_->GetShortcut(KeyContext::PreviewMode, KeyAction::FirstImage),
             QKeySequence(Qt::Key_Home));
}

void TestSettingsDialog::shortcuts_selected_namedWithItsGroup()
{
    // 圖 1, 10: "Group: Action", the global ones with their groups.
    SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"), shortcuts_.get());
    const QLabel* selected = Find<QLabel>(dialog, "shortcutSelected");
    QVERIFY(selected != nullptr);
    const QList<std::pair<QString, QString>> actions{
        {QStringLiteral("Global"), QStringLiteral("Zoom In")},
        {QStringLiteral("File Operations"), QStringLiteral("Cut")},
        {QStringLiteral("Bookmarks"), QStringLiteral("Bookmark Manager")},
        {QStringLiteral("Animation"), QStringLiteral("Loop Animations")},
        {QStringLiteral("Thumbnail Mode"), QStringLiteral("Select All")},
        {QStringLiteral("Preview Mode"), QStringLiteral("First Page")},
        {QStringLiteral("Reading Mode"), QStringLiteral("First Page")}};
    for (const auto& [group, action] : actions) {
        QTreeWidgetItem* item = ShortcutItemIn(dialog, group, action);
        QVERIFY2(item != nullptr, qPrintable(group + u": " + action));
        SelectShortcut(dialog, item);
        QCOMPARE(selected->text(), QString(group + u": " + action));
    }
}

void TestSettingsDialog::shortcuts_conflictWithAHiddenAction_namesItsGroupAndReplaces()
{
    // 圖 1, 10: the action that has the key recorded may be one listed only
    // with Show All, not pressed: named with its group, replaced as any.
    SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"), shortcuts_.get());
    QTreeWidgetItem* double_page =
        ShortcutItemIn(dialog, QStringLiteral("Preview Mode"), QStringLiteral("Double Page"));
    QVERIFY(double_page != nullptr && !double_page->isHidden());
    SelectShortcut(dialog, double_page);
    const QKeySequence key(Qt::CTRL | Qt::Key_X);
    Record(dialog, key);
    QCOMPARE(Find<QLabel>(dialog, "shortcutConflict")->text(),
             QStringLiteral("%1 is already used for “File Operations: Cut”. Replace takes it "
                            "from there.")
                 .arg(Native(key)));
    const QTreeWidgetItem* cut = ShortcutItem(dialog, QStringLiteral("Cut"));
    QVERIFY(cut->isHidden());
    Find<QPushButton>(dialog, "shortcutReplace")->click();
    QCOMPARE(shortcuts_->GetShortcuts(KeyContext::PreviewMode, KeyAction::ToggleDoublePage),
             (QList<QKeySequence>{key}));
    QVERIFY(shortcuts_->GetShortcuts(KeyContext::Global, KeyAction::Cut).isEmpty());
    QVERIFY(cut->text(1).isEmpty());
    QVERIFY(cut->isHidden());
    QPushButton* show_all = Find<QPushButton>(dialog, "shortcutShowAll");
    QVERIFY(show_all != nullptr && !show_all->isChecked());
}

void TestSettingsDialog::shortcuts_importTakesAKeyOfAHiddenAction_namesItsGroup()
{
    // What an import says names the actions as the list does (圖 1, 10):
    // Ctrl+X, Cut's by default, taken for Refresh.
    SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"), shortcuts_.get());
    auto* page = dialog.findChild<ShortcutsPage*>();
    const QList<ShortcutLoadIssue> issues = page->Import(
        QJsonObject{{QStringLiteral("global"),
                     QJsonObject{{QStringLiteral("refresh"), QStringLiteral("Ctrl+X")}}}});
    const QStringList said = ShortcutsPage::IssueLines(issues);
    QCOMPARE(said.size(), 1);
    QVERIFY2(said[0].contains(QStringLiteral("“File Operations: Cut”")) &&
                 said[0].contains(QStringLiteral("“Global: Refresh”")),
             qPrintable(said[0]));
}

void TestSettingsDialog::construct_withoutShortcuts_theOtherCategoriesInTheirOrder()
{
    SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"));
    const CategoryList* tabs = Categories(dialog);
    QVERIFY(tabs != nullptr);
    QStringList names;
    for (int i = 0; i < tabs->CategoryCount(); ++i) {
        names << tabs->CategoryName(i);
    }
    // M14: the reading mode's after the animations'; the first, Appearance
    // before, named General (M14-06). The modes' named as the modes, the
    // animations' after the reading mode's (M18.5-05, -06, the owner). The
    // mouse's without the shortcuts' too: it lists the actions by itself
    // (M26). Their order since M32.5 (實作時的決定 1).
    QCOMPARE(names, (QStringList{QStringLiteral("&General"), QStringLiteral("&Thumbnail Mode"),
                                 QStringLiteral("&Viewing"), QStringLiteral("&Preview Mode"),
                                 QStringLiteral("&Reading Mode"),
                                 QStringLiteral("&Files and Archives"), QStringLiteral("&Mouse"),
                                 QStringLiteral("Performa&nce"), QStringLiteral("&Diagnostics")}));
}

void TestSettingsDialog::tabs_eachSettingIsOnTheTabOfWhatItIsFor()
{
    // M9.5-04: a setting of one part is on that part's tab; Advanced keeps
    // those of both modes (the pixel limit is for every image decoded) and
    // the diagnostics.
    SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"));
    const auto on = [&dialog](const char* name, const QString& tab) {
        const QWidget* widget = dialog.findChild<QWidget*>(QLatin1String(name));
        const QWidget* page = CategoryPage(dialog, tab);
        return widget != nullptr && page != nullptr && page->isAncestorOf(widget);
    };
    // M15 (待確認問題 3、4): the memory together on Advanced, and what both
    // page modes share on General. The memory on its own tab since M18.5-03
    // (Advanced, with its expected use, was taller than the screen), the
    // pixel limit with it (M18.5, 待確認問題 14).
    // The Performance page since M32: the presets, with the threads of
    // Advanced and the frames at once of Animation.
    for (const char* name :
         {"presetStandardRadio", "memoryBar", "thumbnailMemorySlider", "pageMemorySlider",
          "archiveMemorySlider", "decodeMemorySlider", "maxMegapixelsSlider", "preloadPagesSlider",
          "readThreadsSlider", "decodeThreadsSlider", "framesAtOnceSlider"}) {
        QVERIFY2(on(name, QStringLiteral("Performa&nce")), name);
    }
    // What both page modes share: General's since M15, the viewing page's
    // since M32.5 (docs/milestones/M32.5-interface-structure.md, 實作時的決定
    // 1).
    for (const char* name :
         {"interpolationCombo", "shrinkOnlyCheck", "backgroundCombo", "atLastPageCombo",
          "previousFolderPageCombo", "sliderThumbnailsCheck"}) {
        QVERIFY2(on(name, QStringLiteral("&Viewing")), name);
    }
    QVERIFY(on("deleteMethodCombo", QStringLiteral("&Files and Archives")));
    // The animations' own tab (M12-06), the viewing page since M32.5.
    for (const char* name : {"animationAutoplayCheck", "animationLoopCheck", "animationSpeedCombo",
                             "animationTooSlowCombo", "animationDoublePageCombo"}) {
        QVERIFY2(on(name, QStringLiteral("&Viewing")), name);
    }
    // The double page's (M13, 圖 6).
    for (const char* name : {"doublePageCheck", "firstPageSingleCheck", "widePageSingleCheck"}) {
        QVERIFY2(on(name, QStringLiteral("&Preview Mode")), name);
    }
    QVERIFY(on("customScaleSpin", QStringLiteral("&Preview Mode")));  // M14
    // The reading mode's own tab (M14, 圖 3); its interpolation is shared, on
    // General (M15).
    for (const char* name :
         {"readingWidthModeCombo", "readingWidthPercentSpin", "readingMaxWidthCombo",
          "readingPageGapSpin", "readingSmoothScrollingCheck"}) {
        QVERIFY2(on(name, QStringLiteral("&Reading Mode")), name);
    }
    // The layout's, the preview and the reading modes' both (M28).
    for (const char* name : {"layoutTopBarCheck", "layoutBottomBarCheck"}) {
        QVERIFY2(on(name, QStringLiteral("&Viewing")), name);
    }
    QVERIFY(on("openImageModeCombo", QStringLiteral("&General")));   // M14-08
    QVERIFY(on("openFolderModeCombo", QStringLiteral("&General")));  // M14-07
    // The mouse's own tab (M26, 圖 2), with the preview mode's wheel and click
    // that were on its tab.
    for (const char* name : {"clickLayoutCombo", "wheelCombo"}) {
        QVERIFY2(on(name, QStringLiteral("&Mouse")), name);
    }
    for (const MouseList& list : MouseLists()) {
        QVERIFY2(on(list.name, QStringLiteral("&Mouse")), list.name);
    }
    // Advanced's (M15) on the pages of what they are for since M32.5: the
    // names in archives with the files', the search with the thumbnail
    // mode's (the hidden items too, General's), the diagnostics on a page of
    // their own.
    for (const char* name : {"filenameEncodingCombo", "detectEncodingCheck"}) {
        QVERIFY2(on(name, QStringLiteral("&Files and Archives")), name);
    }
    for (const char* name :
         {"searchLevelsSlider", "clearSearchHistoryButton", "showHiddenItemsCheck"}) {
        QVERIFY2(on(name, QStringLiteral("&Thumbnail Mode")), name);
    }
    for (const char* name : {"logLevelCombo", "maxLogFilesSlider", "debugOverlayCheck"}) {
        QVERIFY2(on(name, QStringLiteral("&Diagnostics")), name);
    }
}

void TestSettingsDialog::general_openImageMode_thePreviewOrTheReadingMode()
{
    // M14-08 (圖 7): on the General tab, in place of the Reading tab's check
    // box; applied at once.
    settings_->SetOpenImageMode(ViewMode::Reading);
    SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"));
    QSignalSpy changed(&dialog, &SettingsDialog::SettingsChanged);
    auto* mode = Find<QComboBox>(dialog, "openImageModeCombo");
    QCOMPARE(mode->count(), 2);
    QCOMPARE(mode->itemText(0), QStringLiteral("Preview mode"));
    QCOMPARE(mode->itemText(1), QStringLiteral("Reading mode"));
    QCOMPARE(mode->currentIndex(), 1);
    mode->setCurrentIndex(0);
    QCOMPARE(settings_->GetOpenImageMode(), ViewMode::Preview);
    QCOMPARE(changed.count(), 1);
    QVERIFY(dialog.findChild<QCheckBox*>(QStringLiteral("readingOpenImagesCheck")) == nullptr);
}

void TestSettingsDialog::general_openFolderMode_theThreeModes()
{
    // M14-07 (圖 7): on the General tab, before the images'; applied at once.
    SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"));
    QSignalSpy changed(&dialog, &SettingsDialog::SettingsChanged);
    auto* mode = Find<QComboBox>(dialog, "openFolderModeCombo");
    QCOMPARE(mode->count(), 3);
    QCOMPARE(mode->itemText(0), QStringLiteral("Thumbnail mode"));
    QCOMPARE(mode->itemText(1), QStringLiteral("Preview mode"));
    QCOMPARE(mode->itemText(2), QStringLiteral("Reading mode"));
    QCOMPARE(mode->currentIndex(), 1);  // the preview mode, the default
    mode->setCurrentIndex(2);
    QCOMPARE(settings_->GetOpenFolderMode(), ViewMode::Reading);
    mode->setCurrentIndex(0);
    QCOMPARE(settings_->GetOpenFolderMode(), ViewMode::Thumbnail);
    QCOMPARE(changed.count(), 2);
    const QFormLayout* form = FormOf(mode);
    QVERIFY(form != nullptr);
    QVERIFY(FormRow(form, mode) < FormRow(form, Find<QComboBox>(dialog, "openImageModeCombo")));
}

// viewer.show_hidden_items (docs/milestones/M29-search-covers-sort.md, 設計
// 重點 6; 圖 6): in the Opening group after the images', off at first,
// applied at once.
void TestSettingsDialog::showShortcutsPage_withOrWithoutTheShortcuts_showsItsPageIfAny()
{
    // The welcome screen's link (docs/milestones/M30-startup-history.md,
    // 設計重點 2.2).
    {
        SettingsDialog dialog(*settings_, QStringLiteral("en"), shortcuts_.get());
        CategoryList* tabs = Categories(dialog);
        QCOMPARE(tabs->CurrentCategory(), 0);
        dialog.ShowShortcutsPage();
        QCOMPARE(Pages(dialog)->currentWidget(),
                 CategoryPage(dialog, QStringLiteral("&Keyboard Shortcuts")));
    }
    // No tab of them: the one shown stays.
    SettingsDialog dialog(*settings_, QStringLiteral("en"));
    dialog.ShowShortcutsPage();
    QCOMPARE(Categories(dialog)->CurrentCategory(), 0);
}

void TestSettingsDialog::fileOperations_programs_addRemoveMoveAndRename()
{
    // docs/milestones/M30-startup-history.md, 設計重點 4.1, 圖 3.
    SettingsDialog dialog(*settings_, QStringLiteral("en"));
    QSignalSpy changed(&dialog, &SettingsDialog::SettingsChanged);
    QTreeWidget* list = Find<QTreeWidget>(dialog, "externalProgramsList");
    QCOMPARE(LabelOf(list), QStringLiteral("&External programs:"));
    QCOMPARE(list->headerItem()->text(0), QStringLiteral("Name"));
    QCOMPARE(list->headerItem()->text(1), QStringLiteral("Program"));
    QPushButton* add = Find<QPushButton>(dialog, "addProgramButton");
    QPushButton* remove = Find<QPushButton>(dialog, "removeProgramButton");
    QPushButton* up = Find<QPushButton>(dialog, "moveProgramUpButton");
    QPushButton* down = Find<QPushButton>(dialog, "moveProgramDownButton");
    QVERIFY(!remove->isEnabled() && !up->isEnabled() && !down->isEnabled());
    QStringList chosen{QStringLiteral("C:/Programs/Photoshop.exe"),
                       QStringLiteral("C:/Programs/xnview.exe")};
    QString asked_folder;
    dialog.SetProgramChooser([&chosen, &asked_folder](const QString& folder) {
        asked_folder = folder;
        return chosen.isEmpty() ? std::optional<QString>() : std::optional(chosen.takeFirst());
    });

    add->click();
    add->click();
    QCOMPARE(asked_folder, QStringLiteral("C:/Programs"));  // where the last one is
    using Programs = QList<ExternalProgram>;
    const ExternalProgram photoshop{QStringLiteral("Photoshop"),
                                    QStringLiteral("C:/Programs/Photoshop.exe")};
    const ExternalProgram xnview{QStringLiteral("xnview"),
                                 QStringLiteral("C:/Programs/xnview.exe")};
    QCOMPARE(settings_->GetExternalPrograms(), (Programs{photoshop, xnview}));
    QCOMPARE(list->currentItem(), list->topLevelItem(1));  // the one added
    QVERIFY(up->isEnabled() && !down->isEnabled() && remove->isEnabled());
    // Cancelled: nothing.
    add->click();
    QCOMPARE(settings_->GetExternalPrograms().size(), 2);

    up->click();
    QCOMPARE(settings_->GetExternalPrograms(), (Programs{xnview, photoshop}));
    QCOMPARE(list->currentItem(), list->topLevelItem(0));
    down->click();
    QCOMPARE(settings_->GetExternalPrograms(), (Programs{photoshop, xnview}));

    // The name, edited where it is (F2); empty, the file's again.
    ShowCategory(dialog, QStringLiteral("&Files and Archives"));
    dialog.activateWindow();
    QVERIFY(QTest::qWaitForWindowActive(&dialog));
    list->setCurrentItem(list->topLevelItem(1));
    list->setFocus();
    QTest::keyClick(list, Qt::Key_F2);
    QTRY_VERIFY(list->viewport()->findChild<QLineEdit*>() != nullptr);
    list->topLevelItem(1)->setText(0, QStringLiteral(" XnView MP "));
    QCOMPARE(settings_->GetExternalPrograms().at(1).name, QStringLiteral("XnView MP"));
    list->topLevelItem(1)->setText(0, QString());
    QCOMPARE(settings_->GetExternalPrograms().at(1).name, QStringLiteral("xnview"));
    QCOMPARE(list->topLevelItem(1)->text(0), QStringLiteral("xnview"));

    // Removed: the one after it chosen, else the one before.
    list->setCurrentItem(list->topLevelItem(0));
    remove->click();
    QCOMPARE(settings_->GetExternalPrograms(), Programs{xnview});
    QCOMPARE(list->currentItem(), list->topLevelItem(0));
    remove->click();
    QVERIFY(settings_->GetExternalPrograms().isEmpty());
    QVERIFY(!remove->isEnabled());
    QVERIFY(changed.count() >= 7);
}

void TestSettingsDialog::general_startup_threeChoicesFirstInOpening()
{
    // docs/milestones/M30-startup-history.md, 設計重點 1.1, 待確認問題 2.
    settings_->SetStartupOpen(StartupOpen::LastLocation);
    SettingsDialog dialog(*settings_, QStringLiteral("en"));
    QSignalSpy changed(&dialog, &SettingsDialog::SettingsChanged);
    auto* combo = Find<QComboBox>(dialog, "startupCombo");
    QCOMPARE(GroupOf(combo), QStringLiteral("Opening"));
    QCOMPARE(LabelOf(combo), QStringLiteral("At startup:"));
    QCOMPARE(FormRow(FormOf(combo), Find<QComboBox>(dialog, "openFolderModeCombo")),
             FormRow(FormOf(combo), combo) + 1);
    QStringList items;
    for (int i = 0; i < combo->count(); ++i) {
        items << combo->itemText(i);
    }
    QCOMPARE(items, (QStringList{QStringLiteral("Welcome screen"),
                                 QStringLiteral("Last folder (thumbnail mode)"),
                                 QStringLiteral("Last location and mode")}));
    QCOMPARE(combo->currentData().toInt(), int(StartupOpen::LastLocation));
    QTest::ignoreMessage(QtInfoMsg, "Setting changed: viewer.startup = welcome");
    Choose(combo, int(StartupOpen::Welcome));
    QCOMPARE(settings_->GetStartupOpen(), StartupOpen::Welcome);
    QCOMPARE(changed.count(), 1);
    Find<QPushButton>(dialog, "appearanceDefaults")->click();
    QCOMPARE(settings_->GetStartupOpen(), StartupOpen::LastFolder);
}

void TestSettingsDialog::general_readingHistoryLimit_isWrittenAndRestored()
{
    // docs/milestones/M30-startup-history.md, 設計重點 3.1: in the Opening
    // group, the last; 10 to 1000, 200 at first. The window applies it once
    // the settings close (test_MainWindow).
    SettingsDialog dialog(*settings_, QStringLiteral("en"));
    QSignalSpy changed(&dialog, &SettingsDialog::SettingsChanged);
    auto* slider = Find<QSlider>(dialog, "readingHistoryLimitSlider");
    QCOMPARE(GroupOf(slider), QStringLiteral("Opening"));
    QCOMPARE(LabelOf(slider), QStringLiteral("Reading history ma&ximum:"));
    QCOMPARE(Find<QLabel>(dialog, "readingHistoryLimitValue")->text(),
             QStringLiteral("200 entries"));
    QTest::ignoreMessage(QtInfoMsg, "Setting changed: viewer.reading_history.max_entries = 10");
    slider->setValue(slider->minimum());
    QCOMPARE(settings_->GetReadingHistoryLimit(), 10);
    QCOMPARE(Find<QLabel>(dialog, "readingHistoryLimitValue")->text(),
             QStringLiteral("10 entries"));
    slider->setValue(slider->maximum());
    QCOMPARE(settings_->GetReadingHistoryLimit(), 1000);
    QCOMPARE(changed.count(), 2);
    Find<QPushButton>(dialog, "appearanceDefaults")->click();
    QCOMPARE(settings_->GetReadingHistoryLimit(), 200);
}

void TestSettingsDialog::general_showHiddenItems_isAppliedAtOnce()
{
    SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"));
    QSignalSpy changed(&dialog, &SettingsDialog::SettingsChanged);
    auto* box = Find<QCheckBox>(dialog, "showHiddenItemsCheck");
    QVERIFY(!box->isChecked());
    box->setChecked(true);
    QVERIFY(settings_->GetShowHiddenItems());
    box->setChecked(false);
    QVERIFY(!settings_->GetShowHiddenItems());
    QCOMPARE(changed.count(), 2);
}

void TestSettingsDialog::controls_showTheSettings()
{
    settings_->SetLanguage(QStringLiteral("en"));
    settings_->SetTheme(ThemePreference::Light);
    settings_->SetFontSize(14);
    settings_->SetThumbnailSize(320);
    settings_->SetShowFilenames(false);
    settings_->SetPreviewDisplayMode(DisplayMode::FitWidth);
    settings_->SetReadingDirection(ReadingDirection::LeftToRight);
    settings_->SetPreviewWheelZooms(true);
    settings_->SetPreviewClickToTurn(false);
    settings_->SetMouseAction(KeyContext::PreviewMode, MouseInput::MiddleClick, std::nullopt);
    settings_->SetMouseAction(KeyContext::ReadingMode, MouseInput::RightClick,
                              KeyAction::NextImage);
    settings_->SetSliderThumbnails(false);
    settings_->SetBarMode(LayoutBar::Top, BarMode::AutoHide);
    settings_->SetConfirmMoveToTrash(false);
    settings_->SetExternalPrograms({{QStringLiteral("Viewer"), QStringLiteral("C:/viewer.exe")}});
    settings_->SetReadThreadCount(1);
    settings_->SetThreadCount(6);
    settings_->SetThumbnailMemoryLimitMb(1024);
    settings_->SetPageMemoryLimitMb(512);
    settings_->SetPreloadPages(5);
    settings_->SetShowDebugOverlay(true);
    settings_->SetUseTrash(false);
    settings_->SetMaxImageMegapixels(500);
    settings_->SetLogLevel(LogLevel::Debug);
    settings_->SetMaxLogFiles(20);
    SettingsDialog dialog(*settings_, QStringLiteral("en"));
    QCOMPARE(Find<QComboBox>(dialog, "languageCombo")->currentData().toString(),
             QStringLiteral("en"));
    QCOMPARE(Find<QComboBox>(dialog, "themeCombo")->currentData().toInt(),
             static_cast<int>(ThemePreference::Light));
    QCOMPARE(Find<QComboBox>(dialog, "fontSizeCombo")->currentText(), QStringLiteral("14 pt"));
    QCOMPARE(Find<QLabel>(dialog, "thumbnailSizeValue")->text(), QStringLiteral("320 pixels"));
    QVERIFY(!Find<QCheckBox>(dialog, "showFilenamesCheck")->isChecked());
    QCOMPARE(Find<QComboBox>(dialog, "displayModeCombo")->currentData().toInt(),
             static_cast<int>(DisplayMode::FitWidth));
    QCOMPARE(Find<QComboBox>(dialog, "readingDirectionCombo")->currentData().toInt(),
             static_cast<int>(ReadingDirection::LeftToRight));
    QCOMPARE(Find<QComboBox>(dialog, "wheelCombo")->currentData(), QVariant(true));
    // 1.0's switch off: no page turned (M26, 實作時的決定 20).
    QCOMPARE(Find<QComboBox>(dialog, "clickLayoutCombo")->currentData(),
             QVariant(static_cast<int>(ClickLayout::None)));
    QCOMPARE(Find<QComboBox>(dialog, "previewMiddleClickCombo")->currentText(),
             QStringLiteral("None"));
    QCOMPARE(Find<QComboBox>(dialog, "readingRightClickCombo")->currentText(),
             QStringLiteral("Next Page"));
    QCOMPARE(Find<QComboBox>(dialog, "previewRightClickCombo")->currentText(),
             QStringLiteral("Context Menu"));
    QVERIFY(!Find<QCheckBox>(dialog, "sliderThumbnailsCheck")->isChecked());
    QVERIFY(!Find<QCheckBox>(dialog, "layoutTopBarCheck")->isChecked());
    QVERIFY(Find<QCheckBox>(dialog, "layoutBottomBarCheck")->isChecked());
    QVERIFY(!Find<QCheckBox>(dialog, "confirmTrashCheck")->isChecked());
    const QTreeWidget* programs = Find<QTreeWidget>(dialog, "externalProgramsList");
    QCOMPARE(programs->topLevelItemCount(), 1);
    QCOMPARE(programs->topLevelItem(0)->text(0), QStringLiteral("Viewer"));
    QCOMPARE(programs->topLevelItem(0)->text(1),
             QDir::toNativeSeparators(QStringLiteral("C:/viewer.exe")));
    QCOMPARE(Find<QLabel>(dialog, "readThreadsValue")->text(), QStringLiteral("1"));
    QCOMPARE(Find<QLabel>(dialog, "decodeThreadsValue")->text(), QStringLiteral("6"));
    QCOMPARE(Find<QLabel>(dialog, "thumbnailMemoryValue")->text(), QStringLiteral("1024 MB"));
    QCOMPARE(Find<QLabel>(dialog, "pageMemoryValue")->text(), QStringLiteral("512 MB"));
    QCOMPARE(Find<QLabel>(dialog, "preloadPagesValue")->text(), QStringLiteral("5"));
    QVERIFY(Find<QCheckBox>(dialog, "debugOverlayCheck")->isChecked());
    QCOMPARE(Find<QComboBox>(dialog, "deleteMethodCombo")->currentData(), QVariant(false));
    QCOMPARE(Find<QLabel>(dialog, "maxMegapixelsValue")->text(), QStringLiteral("500 megapixels"));
    QCOMPARE(Find<QComboBox>(dialog, "logLevelCombo")->currentData().toInt(),
             static_cast<int>(LogLevel::Debug));
    QCOMPARE(Find<QLabel>(dialog, "maxLogFilesValue")->text(), QStringLiteral("20"));
}

void TestSettingsDialog::appearance_changes_areWrittenAndSignalled()
{
    SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"));
    QSignalSpy changed(&dialog, &SettingsDialog::SettingsChanged);
    Choose(Find<QComboBox>(dialog, "themeCombo"), static_cast<int>(ThemePreference::System));
    QCOMPARE(settings_->GetTheme(), ThemePreference::System);
    TypeInto(Find<QComboBox>(dialog, "fontSizeCombo"), QStringLiteral("20"));
    QCOMPARE(settings_->GetFontSize(), 20);
    Choose(Find<QComboBox>(dialog, "languageCombo"), QStringLiteral("en"));
    QCOMPARE(settings_->GetLanguage(), QStringLiteral("en"));
    QCOMPARE(changed.count(), 3);
}

void TestSettingsDialog::thumbnails_changes_areWrittenAndSignalled()
{
    SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"));
    QSignalSpy changed(&dialog, &SettingsDialog::SettingsChanged);
    Find<QSlider>(dialog, "thumbnailSizeSlider")->setValue(0);
    QCOMPARE(settings_->GetThumbnailSize(), 64);
    Find<QCheckBox>(dialog, "showFilenamesCheck")->setChecked(false);
    QVERIFY(!settings_->GetShowFilenames());
    Find<QSlider>(dialog, "thumbnailMemorySlider")->setValue(6);  // 4096
    QCOMPARE(settings_->GetThumbnailMemoryLimitMb(), 4096);
    QCOMPARE(changed.count(), 3);
}

void TestSettingsDialog::preview_changes_areWrittenAndSignalled()
{
    // docs/milestones/M7-preview-mode.md, 圖 8: applied at once.
    SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"));
    QSignalSpy changed(&dialog, &SettingsDialog::SettingsChanged);
    QComboBox* display = Find<QComboBox>(dialog, "displayModeCombo");
    QStringList modes;
    for (int i = 0; i < display->count(); ++i) {
        modes << display->itemText(i);
    }
    QCOMPARE(modes, (QStringList{QStringLiteral("Original Size"), QStringLiteral("Fit Width"),
                                 QStringLiteral("Fit Height"), QStringLiteral("Fit Window"),
                                 QStringLiteral("Custom Scale")}));
    display->setCurrentIndex(display->findData(static_cast<int>(DisplayMode::OriginalSize)));
    QCOMPARE(settings_->GetPreviewDisplayMode(), DisplayMode::OriginalSize);
    // The custom scale beside it (M14), typed; only for that display mode.
    auto* custom_scale = Find<QSpinBox>(dialog, "customScaleSpin");
    QCOMPARE(custom_scale->value(), 100);
    QVERIFY(!custom_scale->isEnabled());
    display->setCurrentIndex(display->findData(static_cast<int>(DisplayMode::CustomScale)));
    QCOMPARE(settings_->GetPreviewDisplayMode(), DisplayMode::CustomScale);
    QVERIFY(custom_scale->isEnabled());
    custom_scale->setValue(150);
    QCOMPARE(settings_->GetPreviewCustomScale(), 150);
    QCOMPARE(custom_scale->minimum(), 10);
    QCOMPARE(custom_scale->maximum(), 800);
    QComboBox* direction = Find<QComboBox>(dialog, "readingDirectionCombo");
    direction->setCurrentIndex(
        direction->findData(static_cast<int>(ReadingDirection::LeftToRight)));
    QCOMPARE(settings_->GetReadingDirection(), ReadingDirection::LeftToRight);
    QComboBox* at_last_page = Find<QComboBox>(dialog, "atLastPageCombo");
    QStringList choices;
    for (int i = 0; i < at_last_page->count(); ++i) {
        choices << at_last_page->itemText(i);
    }
    QCOMPARE(choices, (QStringList{QStringLiteral("Go to the Next Folder"),
                                   QStringLiteral("Back to the First Page"),
                                   QStringLiteral("Stay on the Last Page")}));
    at_last_page->setCurrentIndex(at_last_page->findData(static_cast<int>(AtLastPage::FirstPage)));
    QCOMPARE(settings_->GetAtLastPage(), AtLastPage::FirstPage);
    // The wheel and the click on the mouse's tab since M26
    // (mouse_changes_areWrittenAndSignalled()).
    Find<QCheckBox>(dialog, "sliderThumbnailsCheck")->setChecked(false);
    QVERIFY(!settings_->GetSliderThumbnails());
    // Its control bars on General's layout since M28
    // (general_layout_firstOfViewingABoxForEachBarWrittenAtOnce()).
    // M8 (docs/milestones/M8-cache-and-timing.md, 圖 2).
    Find<QSlider>(dialog, "pageMemorySlider")->setValue(0);  // 64
    QCOMPARE(settings_->GetPageMemoryLimitMb(), 64);
    QCOMPARE(Find<QLabel>(dialog, "pageMemoryValue")->text(), QStringLiteral("64 MB"));
    Find<QSlider>(dialog, "preloadPagesSlider")->setValue(0);  // none
    QCOMPARE(settings_->GetPreloadPages(), 0);
    Find<QSlider>(dialog, "preloadPagesSlider")->setValue(10);
    QCOMPARE(settings_->GetPreloadPages(), 10);
    // With the custom scale's two (M14); the control bars' on General's layout
    // since M28.
    QCOMPARE(changed.count(), 9);
}

void TestSettingsDialog::general_layout_firstOfViewingABoxForEachBarWrittenAtOnce()
{
    // docs/milestones/M28-layout.md, 設計重點 7, 圖 1 (M28-01): the first row
    // of what the preview and the reading modes share, a check box for each
    // bar, checked when it always shows, unchecked when it hides; what that
    // is under them. No letters: none of their words is left on the page.
    // Side by side where the room allows, one under the other where not (in
    // English at the largest fonts). The left bar third, auto-hidden by
    // default (docs/milestones/M28.5-left-bar.md, 設計重點 2.1, 圖 5).
    settings_->SetBarMode(LayoutBar::Top, BarMode::AutoHide);
    SettingsDialog dialog(*settings_, QStringLiteral("en"));
    QSignalSpy changed(&dialog, &SettingsDialog::SettingsChanged);
    auto* top = Find<QCheckBox>(dialog, "layoutTopBarCheck");
    auto* bottom = Find<QCheckBox>(dialog, "layoutBottomBarCheck");
    auto* left = Find<QCheckBox>(dialog, "layoutLeftBarCheck");
#ifdef Q_OS_MACOS
    QCOMPARE(top->text(), QStringLiteral("Top bar (toolbar)"));  // the menu bar is the screen's
#else
    QCOMPARE(top->text(), QStringLiteral("Top bar (menu bar, toolbar)"));
#endif
    QCOMPARE(bottom->text(), QStringLiteral("Bottom bar (page slider, status bar)"));
    QCOMPARE(left->text(), QStringLiteral("Left bar (icon bar)"));
    QVERIFY(!top->isChecked());
    QVERIFY(bottom->isChecked());
    QVERIFY(!left->isChecked());
    QCOMPARE(LabelOf(top), QStringLiteral("Layout:"));
    QCOMPARE(Find<QLabel>(dialog, "layoutNote")->text(),
             QStringLiteral("Unchecked, a bar hides automatically: it shows when the mouse goes "
                            "to its edge"));

    ShowCategory(dialog, QStringLiteral("&Viewing"));
    QWidget* row = top->parentWidget();
    QVERIFY(row == bottom->parentWidget());
    QVERIFY(row == left->parentWidget());
    QVERIFY(row->hasHeightForWidth());
    const int one_line = std::max(
        {top->sizeHint().height(), bottom->sizeHint().height(), left->sizeHint().height()});
    QCOMPARE(row->heightForWidth(row->sizeHint().width()), one_line);
    QVERIFY(row->minimumSizeHint().width() < row->sizeHint().width());
    QVERIFY(row->heightForWidth(row->minimumSizeHint().width()) > one_line);
    QCOMPARE(row->height(), row->heightForWidth(row->width()));
    if (row->width() >= row->sizeHint().width()) {
        QCOMPARE(bottom->y(), top->y());
        QCOMPARE(left->y(), top->y());
        QVERIFY(bottom->x() > top->x() + top->width());
        QVERIFY(left->x() > bottom->x() + bottom->width());
    } else {
        QVERIFY(bottom->y() >= top->y() + top->height());
        QVERIFY(left->y() >= bottom->y() + bottom->height());
        QCOMPARE(bottom->x(), top->x());
        QCOMPARE(left->x(), top->x());
    }
    // Tab as they are laid out: after opening (its last, the reading
    // history's since M30), before the interpolation.
    Find<QSlider>(dialog, "readingHistoryLimitSlider")->setFocus();
    QStringList order;
    for (int step = 0; step < 4; ++step) {
        QTest::keyClick(dialog.focusWidget(), Qt::Key_Tab);
        order << dialog.focusWidget()->objectName();
    }
    QCOMPARE(
        order,
        (QStringList{QStringLiteral("layoutTopBarCheck"), QStringLiteral("layoutBottomBarCheck"),
                     QStringLiteral("layoutLeftBarCheck"), QStringLiteral("interpolationCombo")}));

    top->setChecked(true);
    QCOMPARE(settings_->GetBarMode(LayoutBar::Top), BarMode::Shown);
    bottom->setChecked(false);
    QCOMPARE(settings_->GetBarMode(LayoutBar::Bottom), BarMode::AutoHide);
    left->setChecked(true);
    QCOMPARE(settings_->GetBarMode(LayoutBar::Left), BarMode::Shown);
    QCOMPARE(changed.count(), 3);
}

void TestSettingsDialog::general_sliderThumbnails_areNamedForGoingToAPage()
{
    // docs/milestones/M9.5-keyboard.md: they show when the page slider is
    // dragged and when the keys operate it (跳頁時顯示縮圖): the row says
    // when, the box what (M15).
    SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"));
    QCheckBox* box = Find<QCheckBox>(dialog, "sliderThumbnailsCheck");
    QCOMPARE(box->text(), QStringLiteral("&Show thumbnails"));
    QCOMPARE(LabelOf(box), QStringLiteral("Going to a page:"));
}

void TestSettingsDialog::general_interpolation_isListedWithSpeedAndQualityAndApplied()
{
    // docs/milestones/M11-interpolation.md, 圖 2: as the menu names them,
    // with what auto does under it; first of what both page modes share, on
    // General (M15), after the layout's bars since M28 (M28-01).
    settings_->SetPreviewInterpolation(Interpolation::Bicubic);
    SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"));
    QSignalSpy changed(&dialog, &SettingsDialog::SettingsChanged);
    QComboBox* interpolation = Find<QComboBox>(dialog, "interpolationCombo");
    QStringList labels;
    for (int i = 0; i < interpolation->count(); ++i) {
        labels << interpolation->itemText(i);
    }
    // Named "scaling quality" since M32.5 (docs/milestones/
    // M32.5-interface-structure.md, 待確認問題 6): by what each does.
    QCOMPARE(labels, (QStringList{QStringLiteral("Auto (Recommended)"),
                                  QStringLiteral("No Smoothing: Pixels Kept (Nearest Neighbor)"),
                                  QStringLiteral("Fast (Bilinear)"),
                                  QStringLiteral("High Quality (Bicubic)"),
                                  QStringLiteral("Highest Quality (Lanczos)")}));
    const QLabel* row_label = LabelFor(dialog, interpolation);
    QVERIFY(row_label != nullptr);
    QCOMPARE(row_label->text(), QStringLiteral("Scaling &Quality:"));
    QCOMPARE(interpolation->currentData().toInt(), static_cast<int>(Interpolation::Bicubic));
    QCOMPARE(GroupOf(interpolation), QStringLiteral("Display"));  // the viewing page's (M32.5)
    const QFormLayout* form = FormOf(interpolation);
    QCOMPARE(FormRow(form, Find<QCheckBox>(dialog, "layoutTopBarCheck")),
             FormRow(form, Find<QSlider>(dialog, "readingHistoryLimitSlider")) + 2);  // its title
    QCOMPARE(FormRow(form, interpolation),
             FormRow(form, Find<QCheckBox>(dialog, "layoutTopBarCheck")) + 1);
    // Its note right under it, in its row.
    const QLayout* stack = interpolation->parentWidget()->layout();
    QCOMPARE(stack->indexOf(interpolation), 0);
    const auto* note = qobject_cast<QLabel*>(stack->itemAt(1)->widget());
    QVERIFY(note != nullptr);
    // In the options' words, the ways' names in brackets (R4-U76, M33).
    QCOMPARE(note->text(), QStringLiteral("Auto: smooth when shrinking (area averaging), high "
                                          "quality when enlarging (bicubic)"));

    interpolation->setCurrentIndex(
        interpolation->findData(static_cast<int>(Interpolation::Lanczos)));
    QCOMPARE(settings_->GetPreviewInterpolation(), Interpolation::Lanczos);
    QCOMPARE(changed.count(), 1);
}

void TestSettingsDialog::general_shrinkOnly_underTheInterpolationAppliedAtOnce()
{
    // docs/milestones/M27-display-and-switching.md, 圖 8: the row says what,
    // the box how, its note where; under the interpolation.
    SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"));
    QSignalSpy changed(&dialog, &SettingsDialog::SettingsChanged);
    QCheckBox* box = Find<QCheckBox>(dialog, "shrinkOnlyCheck");
    QCOMPARE(box->text(), QStringLiteral("S&hrink only, never enlarge"));  // H: M32.5
    QCOMPARE(LabelOf(box), QStringLiteral("Image size:"));
    QVERIFY(!box->isChecked());
    QCOMPARE(GroupOf(box), QStringLiteral("Display"));
    const QFormLayout* form = FormOf(box);
    QCOMPARE(FormRow(form, box), FormRow(form, Find<QComboBox>(dialog, "interpolationCombo")) + 1);
    const QLayout* stack = box->parentWidget()->layout();
    QCOMPARE(stack->indexOf(box), 0);
    const auto* note = qobject_cast<QLabel*>(stack->itemAt(1)->widget());
    QVERIFY(note != nullptr);
    QCOMPARE(note->text(),
             QStringLiteral("Fit window, width and height, and the reading mode's page width"));

    box->setChecked(true);
    QVERIFY(settings_->GetShrinkOnly());
    QCOMPARE(changed.count(), 1);
    box->setChecked(false);
    QVERIFY(!settings_->GetShrinkOnly());
    QCOMPARE(changed.count(), 2);
}

void TestSettingsDialog::general_background_underTheShrinkOnlyWithItsSwatch()
{
    // docs/milestones/M27-display-and-switching.md, 圖 8: under the shrink
    // only, the colours of 設計重點 2 in order, the theme's first; on the
    // right of the list and as high as it, its swatch shows the colour, the
    // theme's own for the theme's. On the viewing page since M32.5.
    SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"));
    ShowCategory(dialog, QStringLiteral("&Viewing"));
    QComboBox* combo = Find<QComboBox>(dialog, "backgroundCombo");
    QPushButton* swatch = Find<QPushButton>(dialog, "backgroundSwatch");
    QCOMPARE(LabelOf(combo), QStringLiteral("&Background:"));
    QCOMPARE(GroupOf(combo), QStringLiteral("Display"));
    const QFormLayout* form = FormOf(combo);
    QCOMPARE(FormRow(form, combo), FormRow(form, Find<QCheckBox>(dialog, "shrinkOnlyCheck")) + 1);
    QCOMPARE(FormRow(form, swatch), FormRow(form, combo));
    QCOMPARE(swatch->parentWidget(), combo->parentWidget());
    QVERIFY(swatch->geometry().left() > combo->geometry().right());
    QCOMPARE(swatch->geometry().top(), combo->geometry().top());
    QCOMPARE(swatch->height(), combo->height());

    using Kind = PageBackground::Kind;
    const QList<std::pair<QString, Kind>> items{{QStringLiteral("Same as the Theme"), Kind::Theme},
                                                {QStringLiteral("Black"), Kind::Black},
                                                {QStringLiteral("White"), Kind::White},
                                                {QStringLiteral("Gray"), Kind::Gray},
                                                {QStringLiteral("Custom…"), Kind::Custom}};
    QCOMPARE(combo->count(), items.size());
    for (int i = 0; i < items.size(); ++i) {
        QCOMPARE(combo->itemText(i), items.at(i).first);
        QCOMPARE(combo->itemData(i).toInt(), static_cast<int>(items.at(i).second));
    }
    QCOMPARE(combo->currentData().toInt(), static_cast<int>(Kind::Theme));
    QCOMPARE(SwatchColour(*swatch), CurrentTheme().content.name());
    QCOMPARE(swatch->toolTip(), QStringLiteral("Choose a color"));
}

void TestSettingsDialog::general_background_aColourOfTheList_writtenAtOnce()
{
    // Black, white, gray and the theme's again: written and shown in the
    // swatch at once, without the colour picker.
    SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"));
    int picked = 0;
    dialog.SetColorPicker([&picked](const QColor& /*now*/) -> std::optional<QColor> {
        ++picked;
        return std::nullopt;
    });
    dialog.show();
    QVERIFY(QTest::qWaitForWindowExposed(&dialog));
    QSignalSpy changed(&dialog, &SettingsDialog::SettingsChanged);
    QComboBox* combo = Find<QComboBox>(dialog, "backgroundCombo");
    QPushButton* swatch = Find<QPushButton>(dialog, "backgroundSwatch");
    using Kind = PageBackground::Kind;
    const QList<std::pair<Kind, QString>> colours{{Kind::Black, QStringLiteral("#000000")},
                                                  {Kind::White, QStringLiteral("#ffffff")},
                                                  {Kind::Gray, QStringLiteral("#808080")},
                                                  {Kind::Theme, CurrentTheme().content.name()}};
    for (const auto& [kind, colour] : colours) {
        Choose(combo, static_cast<int>(kind));
        QCOMPARE(settings_->GetPageBackground(), PageBackground{.kind = kind});
        QCOMPARE(SwatchColour(*swatch), colour);
    }
    QCOMPARE(changed.count(), colours.size());
    QCOMPARE(picked, 0);
}

void TestSettingsDialog::general_background_custom_pickedFromTheColourNow()
{
    // "Custom…" opens the colour picker at the colour the pages have now;
    // the colour picked is written as the pages' own, and shown.
    settings_->SetPageBackground(PageBackground{.kind = PageBackground::Kind::Gray});
    SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"));
    QStringList asked;
    dialog.SetColorPicker([&asked](const QColor& now) -> std::optional<QColor> {
        asked << now.name();
        return QColor(0x33, 0x66, 0x99);
    });
    dialog.show();
    QVERIFY(QTest::qWaitForWindowExposed(&dialog));
    QSignalSpy changed(&dialog, &SettingsDialog::SettingsChanged);
    QComboBox* combo = Find<QComboBox>(dialog, "backgroundCombo");
    QCOMPARE(combo->currentData().toInt(), static_cast<int>(PageBackground::Kind::Gray));
    Choose(combo, static_cast<int>(PageBackground::Kind::Custom));
    QCOMPARE(asked, QStringList{QStringLiteral("#808080")});
    QCOMPARE(settings_->GetPageBackground(), (PageBackground{.kind = PageBackground::Kind::Custom,
                                                             .custom = QColor(0x33, 0x66, 0x99)}));
    QCOMPARE(combo->currentData().toInt(), static_cast<int>(PageBackground::Kind::Custom));
    QCOMPARE(SwatchColour(*Find<QPushButton>(dialog, "backgroundSwatch")),
             QStringLiteral("#336699"));
    QCOMPARE(changed.count(), 1);
}

void TestSettingsDialog::general_background_pickCancelled_staysAsItWas()
{
    // The colour picker cancelled, from "Custom…" or the swatch: the list
    // back on the colour the pages have, nothing written.
    settings_->SetPageBackground(PageBackground{.kind = PageBackground::Kind::White});
    SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"));
    int asked = 0;
    dialog.SetColorPicker([&asked](const QColor& /*now*/) -> std::optional<QColor> {
        ++asked;
        return std::nullopt;
    });
    dialog.show();
    QVERIFY(QTest::qWaitForWindowExposed(&dialog));
    QSignalSpy changed(&dialog, &SettingsDialog::SettingsChanged);
    QComboBox* combo = Find<QComboBox>(dialog, "backgroundCombo");
    QPushButton* swatch = Find<QPushButton>(dialog, "backgroundSwatch");
    Choose(combo, static_cast<int>(PageBackground::Kind::Custom));
    QCOMPARE(asked, 1);
    QCOMPARE(combo->currentData().toInt(), static_cast<int>(PageBackground::Kind::White));
    swatch->click();
    QCOMPARE(asked, 2);
    QCOMPARE(combo->currentData().toInt(), static_cast<int>(PageBackground::Kind::White));
    QCOMPARE(settings_->GetPageBackground(), PageBackground{.kind = PageBackground::Kind::White});
    QCOMPARE(SwatchColour(*swatch), QStringLiteral("#ffffff"));
    QCOMPARE(changed.count(), 0);
}

void TestSettingsDialog::general_background_swatch_picksAColourOfItsOwn()
{
    // The swatch opens the colour picker at the colour the pages have, the
    // theme's too; the colour picked is the pages' own, the list says so.
    SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"));
    QStringList asked;
    QColor next(0xFF, 0xF5, 0xCC);
    dialog.SetColorPicker([&asked, &next](const QColor& now) -> std::optional<QColor> {
        asked << now.name();
        return next;
    });
    dialog.show();
    QVERIFY(QTest::qWaitForWindowExposed(&dialog));
    QSignalSpy changed(&dialog, &SettingsDialog::SettingsChanged);
    QComboBox* combo = Find<QComboBox>(dialog, "backgroundCombo");
    QPushButton* swatch = Find<QPushButton>(dialog, "backgroundSwatch");
    swatch->click();
    QCOMPARE(asked, QStringList{CurrentTheme().content.name()});
    QCOMPARE(settings_->GetPageBackground(),
             (PageBackground{.kind = PageBackground::Kind::Custom, .custom = next}));
    QCOMPARE(combo->currentData().toInt(), static_cast<int>(PageBackground::Kind::Custom));
    QCOMPARE(SwatchColour(*swatch), QStringLiteral("#fff5cc"));
    next = QColor(0x1E, 0x3A, 0x5F);
    swatch->click();
    QCOMPARE(asked.last(), QStringLiteral("#fff5cc"));
    QCOMPARE(SwatchColour(*swatch), QStringLiteral("#1e3a5f"));
    QCOMPARE(settings_->GetPageBackground().custom, next);
    QCOMPARE(changed.count(), 2);
}

void TestSettingsDialog::general_previousFolderPage_underAfterTheLastPageWrittenAndRestored()
{
    // docs/milestones/M27-display-and-switching.md, M27-01: in the row after
    // the last page's, the previous folder's first page and its last page;
    // the setting shown, written at once and logged in the words of the
    // settings file, restored to the first page (as before M27-01).
    settings_->SetPreviousFolderPage(PreviousFolderPage::LastPage);
    SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"));
    QSignalSpy changed(&dialog, &SettingsDialog::SettingsChanged);
    QComboBox* combo = Find<QComboBox>(dialog, "previousFolderPageCombo");
    QVERIFY(combo != nullptr);
    QCOMPARE(LabelOf(combo), QStringLiteral("Paging ba&ck past the first page:"));
    QCOMPARE(GroupOf(combo), QStringLiteral("Turning Pages"));
    const QFormLayout* form = FormOf(combo);
    QCOMPARE(FormRow(form, combo), FormRow(form, Find<QComboBox>(dialog, "atLastPageCombo")) + 1);
    QCOMPARE(combo->count(), 2);
    QCOMPARE(combo->itemText(0), QStringLiteral("Previous Folder's First Page"));
    QCOMPARE(combo->itemData(0).toInt(), static_cast<int>(PreviousFolderPage::FirstPage));
    QCOMPARE(combo->itemText(1), QStringLiteral("Previous Folder's Last Page"));
    QCOMPARE(combo->itemData(1).toInt(), static_cast<int>(PreviousFolderPage::LastPage));
    QCOMPARE(combo->currentData().toInt(), static_cast<int>(PreviousFolderPage::LastPage));

    QTest::ignoreMessage(QtInfoMsg,
                         "Setting changed: viewer.preview_mode.previous_folder_page = first_page");
    combo->setCurrentIndex(0);
    QCOMPARE(settings_->GetPreviousFolderPage(), PreviousFolderPage::FirstPage);
    combo->setCurrentIndex(1);
    QCOMPARE(settings_->GetPreviousFolderPage(), PreviousFolderPage::LastPage);
    QCOMPARE(changed.count(), 2);

    // Tab from the last page's list to it, then to going to a page's.
    ShowCategory(dialog, QStringLiteral("&Viewing"));
    Find<QComboBox>(dialog, "atLastPageCombo")->setFocus();
    QTest::keyClick(dialog.focusWidget(), Qt::Key_Tab);
    QCOMPARE(dialog.focusWidget(), combo);
    QTest::keyClick(combo, Qt::Key_Tab);
    QCOMPARE(dialog.focusWidget(), Find<QCheckBox>(dialog, "sliderThumbnailsCheck"));

    Find<QPushButton>(dialog, "viewingDefaults")->click();  // the viewing page's (M32.5)
    QCOMPARE(settings_->GetPreviousFolderPage(), PreviousFolderPage::FirstPage);
    QCOMPARE(combo->currentData().toInt(), static_cast<int>(PreviousFolderPage::FirstPage));
}

void TestSettingsDialog::general_previousFolderPage_onlyWhenGoingToTheNextFolder()
{
    // M27-01: turning back from the first page opens the previous folder only
    // when the last page goes on to the next one: otherwise the list is
    // grayed, as the animations' when decoding cannot keep up without
    // autoplay, its value kept.
    settings_->SetAtLastPage(AtLastPage::Stay);
    settings_->SetPreviousFolderPage(PreviousFolderPage::LastPage);
    SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"));
    QComboBox* at_last_page = Find<QComboBox>(dialog, "atLastPageCombo");
    QComboBox* combo = Find<QComboBox>(dialog, "previousFolderPageCombo");
    QVERIFY(!combo->isEnabled());
    QCOMPARE(combo->currentData().toInt(), static_cast<int>(PreviousFolderPage::LastPage));
    at_last_page->setCurrentIndex(at_last_page->findData(static_cast<int>(AtLastPage::NextFolder)));
    QVERIFY(combo->isEnabled());
    at_last_page->setCurrentIndex(at_last_page->findData(static_cast<int>(AtLastPage::FirstPage)));
    QVERIFY(!combo->isEnabled());
    QCOMPARE(settings_->GetPreviousFolderPage(), PreviousFolderPage::LastPage);
    // Restored: to the next folder again, so usable.
    Find<QPushButton>(dialog, "viewingDefaults")->click();  // the viewing page's (M32.5)
    QVERIFY(combo->isEnabled());
}

void TestSettingsDialog::general_previousFolderPage_chineseWords_asTheOwnerNamedThem()
{
    // M27-01: 往前翻過第一頁時：上一本的第一頁、上一本的最後一頁（M33，R2-U54）.
    QTranslator translator;
    QVERIFY(translator.load(QStringLiteral(":/i18n/tsuzuku_zh_TW.qm")));
    QCoreApplication::installTranslator(&translator);
    const auto remove =
        qScopeGuard([&translator] { QCoreApplication::removeTranslator(&translator); });
    SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"));
    QComboBox* combo = Find<QComboBox>(dialog, "previousFolderPageCombo");
    QVERIFY(combo != nullptr);
    QCOMPARE(LabelOf(combo), QStringLiteral("往前翻過第一頁時(&C)："));
    QCOMPARE(combo->itemText(0), QStringLiteral("上一本的第一頁"));
    QCOMPARE(combo->itemText(1), QStringLiteral("上一本的最後一頁"));
}

void TestSettingsDialog::animation_tab_hasTheAnimationSettingsAndAppliesThem()
{
    // docs/milestones/M12-animation.md, 圖 4: autoplay and looping and the
    // speeds as the menu names them, on a tab of their own (M12-06; they were
    // on the preview's). The frames decoded at once on the Performance page
    // since M32 (performance_framesAtOnce_automaticByTheDecodingThreads()).
    settings_->SetPreviewAnimationLoop(false);
    settings_->SetPreviewAnimationSpeed(1.5);
    SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"));
    QSignalSpy changed(&dialog, &SettingsDialog::SettingsChanged);
    QCheckBox* autoplay = Find<QCheckBox>(dialog, "animationAutoplayCheck");
    QCheckBox* loop = Find<QCheckBox>(dialog, "animationLoopCheck");
    QComboBox* speed = Find<QComboBox>(dialog, "animationSpeedCombo");
    QComboBox* too_slow = Find<QComboBox>(dialog, "animationTooSlowCombo");
    QVERIFY(autoplay->isChecked());
    QVERIFY(!loop->isChecked());
    QCOMPARE(speed->count(), 10);  // a quarter apart (M12-01)
    QCOMPARE(speed->itemText(0), QStringLiteral("0.25×"));
    QCOMPARE(speed->itemText(3), QStringLiteral("1×"));
    QCOMPARE(speed->itemText(4), QStringLiteral("1.25×"));
    QCOMPARE(speed->itemText(9), QStringLiteral("2.5×"));
    QCOMPARE(speed->currentData().toDouble(), 1.5);
    // Too slow to decode (M12-08): by default, not played by itself.
    QCOMPARE(too_slow->count(), 2);
    QCOMPARE(too_slow->itemText(0), QStringLiteral("Don't Autoplay (Show a Notice)"));
    QCOMPARE(too_slow->itemText(1), QStringLiteral("Play as Usual"));
    QCOMPARE(too_slow->currentData().toBool(), true);
    QVERIFY(too_slow->isEnabled());
    // Playing first (M15): autoplay and looping in a row, then what to do when
    // the decoding cannot keep up (autoplay decides it), the speed; the
    // double page's after (M12-07, M12-08). On the viewing page since M32.5,
    // after what both page modes share.
    QCOMPARE(
        Groups(dialog, QStringLiteral("&Viewing")),
        (QStringList{QStringLiteral("Display"), QStringLiteral("Turning Pages"),
                     QStringLiteral("Animation"), QStringLiteral("Animation in Double Page")}));
    const QFormLayout* form = FormOf(speed);
    QVERIFY(form != nullptr);
    QCOMPARE(GroupOf(autoplay), QStringLiteral("Animation"));
    QCOMPARE(FormRow(form, loop), FormRow(form, autoplay));
    QCOMPARE(LabelOf(autoplay), QStringLiteral("Playing:"));
    QCOMPARE(FormRow(form, too_slow), FormRow(form, autoplay) + 1);
    QCOMPARE(FormRow(form, speed), FormRow(form, too_slow) + 1);
    QCOMPARE(GroupOf(Find<QComboBox>(dialog, "animationDoublePageCombo")),
             QStringLiteral("Animation in Double Page"));  // M13
    QStringList notes;
    for (const QLabel* label :
         CategoryPage(dialog, QStringLiteral("&Viewing"))->findChildren<QLabel*>()) {
        notes << label->text();
    }
    // Preparing, as the Performance page says (R4-U76, M33).
    QVERIFY2(notes.contains(QStringLiteral("Animations whose frames do not all fit, when "
                                           "preparing them takes longer than playing them.")),
             qPrintable(notes.join(u'\n')));
    // Nothing of them left on the preview's tab.
    const QWidget* preview = CategoryPage(dialog, QStringLiteral("&Preview Mode"));
    QVERIFY(!preview->isAncestorOf(speed));
    for (const QLabel* label : preview->findChildren<QLabel*>()) {
        QVERIFY2(label->text() != QLatin1String("Animation:"), "a row left on the preview's tab");
    }

    too_slow->setCurrentIndex(too_slow->findData(false));
    QVERIFY(!settings_->GetPreviewAnimationStopWhenTooSlow());
    autoplay->setChecked(false);
    QVERIFY(!settings_->GetPreviewAnimationAutoplay());
    QVERIFY(!too_slow->isEnabled());  // nothing plays by itself
    loop->setChecked(true);
    QVERIFY(settings_->GetPreviewAnimationLoop());
    speed->setCurrentIndex(speed->findData(2.5));
    QCOMPARE(settings_->GetPreviewAnimationSpeed(), 2.5);
    autoplay->setChecked(true);
    QVERIFY(too_slow->isEnabled());
    QCOMPARE(changed.count(), 5);
}

void TestSettingsDialog::preview_doublePage_showsAndWritesItsSettingsAboveTheReadingDirection()
{
    // docs/milestones/M13-double-page.md, 圖 6, above the reading direction
    // since M26.5-04, whose note says the side of each spread's first page
    // too; the cover and the wide pages alone can be set in the single page
    // as well.
    settings_->SetDoublePageFirstPageSingle(false);
    SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"));
    QSignalSpy changed(&dialog, &SettingsDialog::SettingsChanged);
    QCheckBox* double_page = Find<QCheckBox>(dialog, "doublePageCheck");
    QCheckBox* first_page = Find<QCheckBox>(dialog, "firstPageSingleCheck");
    QCheckBox* wide_page = Find<QCheckBox>(dialog, "widePageSingleCheck");
    // M15: the letters none of a tab's.
    QCOMPARE(double_page->text(), QStringLiteral("Show two pages &side by side"));
    QCOMPARE(LabelOf(double_page), QStringLiteral("Double page:"));  // M15
    QCOMPARE(first_page->text(), QStringLiteral("Show the first page &alone (the cover)"));
    QCOMPARE(wide_page->text(), QStringLiteral("Show wide pages a&lone"));
    QVERIFY(!double_page->isChecked());
    QVERIFY(!first_page->isChecked());
    QVERIFY(wide_page->isChecked());
    QVERIFY(first_page->isEnabled());
    QVERIFY(wide_page->isEnabled());

    // The double page right after the display mode, above the reading and
    // the page turn directions (M26.5-04, 圖 2) and the auto-rotation after
    // them (M27-14; before them until then, 圖 9), its two rules under it
    // with the note saying so (M15); the reading direction's note right
    // under it.
    QComboBox* direction = Find<QComboBox>(dialog, "readingDirectionCombo");
    const QFormLayout* form = FormOf(direction);
    QVERIFY(form != nullptr);
    const auto* note =
        qobject_cast<QLabel*>(direction->parentWidget()->layout()->itemAt(1)->widget());
    QVERIFY(note != nullptr);
    QCOMPARE(note->text(), QStringLiteral("Where pages wider than the window start, and on which "
                                          "side each spread's first page is"));
    const int row = FormRow(form, Find<QComboBox>(dialog, "displayModeCombo")) + 1;
    for (QCheckBox* box : {double_page, first_page, wide_page}) {
        QCOMPARE(FormRow(form, box), row);
    }
    QCOMPARE(FormRow(form, direction), row + 1);
    QCOMPARE(FormRow(form, Find<QComboBox>(dialog, "arrowKeysCombo")), row + 2);
    QCOMPARE(FormRow(form, Find<QComboBox>(dialog, "autoRotateCombo")), row + 3);
    const QLayout* stack = double_page->parentWidget()->layout();
    QCOMPARE(stack->count(), 4);
    const auto* rules = stack->itemAt(3)->widget()->findChild<QLabel*>();
    QVERIFY(rules != nullptr);
    QCOMPARE(rules->text(), QStringLiteral("These two are for the double page."));

    double_page->setChecked(true);
    QVERIFY(settings_->GetDoublePage());
    first_page->setChecked(true);
    QVERIFY(settings_->GetDoublePageFirstPageSingle());
    wide_page->setChecked(false);
    QVERIFY(!settings_->GetDoublePageWidePageSingle());
    QCOMPARE(changed.count(), 3);

    // Tab as they are laid out: from the display mode to the double page's,
    // then the reading and the page turn directions and the auto-rotation
    // (M27-14); the control bars on General's layout since M28.
    ShowCategory(dialog, QStringLiteral("&Preview Mode"));
    Find<QComboBox>(dialog, "displayModeCombo")->setFocus();
    QStringList order;
    for (int step = 0; step < 7; ++step) {
        QTest::keyClick(dialog.focusWidget(), Qt::Key_Tab);
        order << dialog.focusWidget()->objectName();
    }
    QCOMPARE(order,
             (QStringList{QStringLiteral("doublePageCheck"), QStringLiteral("firstPageSingleCheck"),
                          QStringLiteral("widePageSingleCheck"),
                          QStringLiteral("readingDirectionCombo"), QStringLiteral("arrowKeysCombo"),
                          QStringLiteral("autoRotateCombo"), QStringLiteral("previewDefaults")}));
}

void TestSettingsDialog::preview_arrowKeys_underTheReadingDirectionWrittenAndRestored()
{
    // M26.5, 圖 2 (1, 3): which way the preview mode's → and ← turn the
    // pages, in the row after the reading direction's, with a letter of its
    // own (mnemonics_eachCategoryInEachLanguage_eachLetterOnce()); the setting shown, written
    // at once, and restored to the right one being the next page.
    settings_->SetArrowKeyTurn(ArrowKeyTurn::LeftNext);
    SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"));
    QSignalSpy changed(&dialog, &SettingsDialog::SettingsChanged);
    QComboBox* arrows = Find<QComboBox>(dialog, "arrowKeysCombo");
    QVERIFY(arrows != nullptr);
    QStringList items;
    for (int i = 0; i < arrows->count(); ++i) {
        items << arrows->itemText(i);
    }
    // The way the next page is turned, as the owner named them in the
    // acceptance (M26.5-01).
    QCOMPARE(items, (QStringList{QStringLiteral("Left to Right"), QStringLiteral("Right to Left"),
                                 QStringLiteral("Same as the Reading Direction")}));
    QCOMPARE(arrows->currentData().toInt(), static_cast<int>(ArrowKeyTurn::LeftNext));

    const QFormLayout* form = FormOf(arrows);
    QVERIFY(form != nullptr);
    const int row = FormRow(form, arrows);
    QCOMPARE(row, FormRow(form, Find<QComboBox>(dialog, "readingDirectionCombo")) + 1);
    const auto* label = qobject_cast<QLabel*>(form->itemAt(row, QFormLayout::LabelRole)->widget());
    QVERIFY(label != nullptr);
    QCOMPARE(label->text(), QStringLiteral("Page turn dire&ction:"));
    QCOMPARE(label->buddy(), arrows);

    for (const ArrowKeyTurn turn :
         {ArrowKeyTurn::ByReadingDirection, ArrowKeyTurn::RightNext, ArrowKeyTurn::LeftNext}) {
        Choose(arrows, static_cast<int>(turn));
        QCOMPARE(settings_->GetArrowKeyTurn(), turn);
    }
    QCOMPARE(changed.count(), 3);
    Find<QPushButton>(dialog, "previewDefaults")->click();
    QCOMPARE(settings_->GetArrowKeyTurn(), ArrowKeyTurn::RightNext);
    QCOMPARE(arrows->currentData().toInt(), static_cast<int>(ArrowKeyTurn::RightNext));
}

void TestSettingsDialog::preview_arrowKeys_chineseNames_asTheOwnerNamedThem()
{
    // M26.5-01: in Chinese as the owner named them in the acceptance: the
    // setting and its three, the way the next page is turned; the actions
    // it is for, on the shortcuts' and the mouse's tabs and in its note.
    QTranslator translator;
    QVERIFY(translator.load(QStringLiteral(":/i18n/tsuzuku_zh_TW.qm")));
    QCoreApplication::installTranslator(&translator);
    const auto remove =
        qScopeGuard([&translator] { QCoreApplication::removeTranslator(&translator); });
    SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"));
    QComboBox* arrows = Find<QComboBox>(dialog, "arrowKeysCombo");
    QVERIFY(arrows != nullptr);
    QStringList items;
    for (int i = 0; i < arrows->count(); ++i) {
        items << arrows->itemText(i);
    }
    QCOMPARE(items, (QStringList{QStringLiteral("由左向右"), QStringLiteral("由右向左"),
                                 QStringLiteral("依閱讀方向")}));
    const QFormLayout* form = FormOf(arrows);
    QVERIFY(form != nullptr);
    const auto* label = qobject_cast<QLabel*>(
        form->itemAt(FormRow(form, arrows), QFormLayout::LabelRole)->widget());
    QVERIFY(label != nullptr);
    QCOMPARE(label->text(), QStringLiteral("翻頁方向(&C)："));
    QCOMPARE(ShortcutsPage::ActionText(KeyContext::PreviewMode, KeyAction::TurnPageRight),
             QStringLiteral("由左向右翻頁"));
    QCOMPARE(ShortcutsPage::ActionText(KeyContext::PreviewMode, KeyAction::TurnPageLeft),
             QStringLiteral("由右向左翻頁"));
}

void TestSettingsDialog::preview_widePageRatio_besideTheWidePagesEditableOnlyWhenChecked()
{
    // M27, 圖 9 (1): the threshold in the row of the wide pages alone, after
    // its words, 1.00-2.00 to two decimals, 0.05 a step; only while the
    // wide pages are alone (設計重點 4). Written at once, kept while they are
    // paired, restored to 1.00.
    settings_->SetDoublePageWidePageRatio(1.3);
    SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"));
    QSignalSpy changed(&dialog, &SettingsDialog::SettingsChanged);
    QCheckBox* wide_page = Find<QCheckBox>(dialog, "widePageSingleCheck");
    auto* ratio = Find<QDoubleSpinBox>(dialog, "widePageRatioSpin");
    QVERIFY(ratio != nullptr);
    QCOMPARE(ratio->minimum(), 1.0);
    QCOMPARE(ratio->maximum(), 2.0);
    QCOMPARE(ratio->decimals(), 2);
    QCOMPARE(ratio->singleStep(), 0.05);
    QCOMPARE(ratio->text(), QStringLiteral("1.30"));
    auto* words = Find<QLabel>(dialog, "widePageRatioLabel");
    QVERIFY(words != nullptr);
    QCOMPARE(words->text(), QStringLiteral("Width ÷ height >"));
    QCOMPARE(words->buddy(), ratio);
    const QFormLayout* form = FormOf(ratio);
    QVERIFY(form != nullptr);
    QCOMPARE(FormRow(form, ratio), FormRow(form, wide_page));
    QCOMPARE(wide_page->parentWidget(), ratio->parentWidget());  // in the check box's line
    ShowCategory(dialog, QStringLiteral("&Preview Mode"));
    const auto left = [&dialog](const QWidget* widget) {
        return widget->mapTo(&dialog, QPoint()).x();
    };
    const auto middle = [&dialog](const QWidget* widget) {
        return widget->mapTo(&dialog, QPoint(0, widget->height() / 2)).y();
    };
    QTRY_VERIFY(left(words) >= left(wide_page) + wide_page->width());
    QVERIFY(left(ratio) >= left(words) + words->width());
    QVERIFY2(qAbs(middle(words) - middle(wide_page)) <= 1,
             qPrintable(QStringLiteral("%1, %2").arg(middle(words)).arg(middle(wide_page))));
    QVERIFY2(qAbs(middle(ratio) - middle(wide_page)) <= 1,
             qPrintable(QStringLiteral("%1, %2").arg(middle(ratio)).arg(middle(wide_page))));

    // Only while the wide pages are alone; kept while they are paired.
    QVERIFY(ratio->isEnabled());
    QVERIFY(words->isEnabled());
    wide_page->setChecked(false);
    QVERIFY(!ratio->isEnabled());
    QVERIFY(!words->isEnabled());
    QCOMPARE(settings_->GetDoublePageWidePageRatio(), 1.3);
    wide_page->setChecked(true);
    QVERIFY(ratio->isEnabled());
    QVERIFY(words->isEnabled());
    QCOMPARE(changed.count(), 2);

    // Written at once, logged as settings.json has it; 0.05 a step.
    QTest::ignoreMessage(QtInfoMsg, "Setting changed: viewer.double_page.wide_page_ratio = 1.45");
    ratio->setValue(1.45);
    QCOMPARE(settings_->GetDoublePageWidePageRatio(), 1.45);
    QCOMPARE(changed.count(), 3);
    QTest::keyClick(ratio, Qt::Key_Up);
    QCOMPARE(settings_->GetDoublePageWidePageRatio(), 1.5);
    QTest::keyClick(ratio, Qt::Key_Down);
    QTest::keyClick(ratio, Qt::Key_Down);
    QCOMPARE(settings_->GetDoublePageWidePageRatio(), 1.4);
    QCOMPARE(ratio->text(), QStringLiteral("1.40"));
    QCOMPARE(changed.count(), 6);
    // From a value typed, a step from it (as Qt's number boxes step).
    ratio->selectAll();
    QTest::keyClicks(ratio, QStringLiteral("1.03"));
    QTest::keyClick(ratio, Qt::Key_Up);
    QCOMPARE(settings_->GetDoublePageWidePageRatio(), 1.08);
    QCOMPARE(ratio->text(), QStringLiteral("1.08"));

    // Tab from the check box to it, then to the reading direction (the
    // auto-rotation after the page turn direction, M27-14); past it while
    // it cannot be changed.
    wide_page->setFocus();
    QTest::keyClick(wide_page, Qt::Key_Tab);
    QCOMPARE(dialog.focusWidget(), ratio);
    QTest::keyClick(ratio, Qt::Key_Tab);
    QCOMPARE(dialog.focusWidget(), Find<QComboBox>(dialog, "readingDirectionCombo"));
    wide_page->setChecked(false);
    wide_page->setFocus();
    QTest::keyClick(wide_page, Qt::Key_Tab);
    QCOMPARE(dialog.focusWidget(), Find<QComboBox>(dialog, "readingDirectionCombo"));

    // Restored with the tab's defaults: 1.00, the wide pages alone.
    Find<QPushButton>(dialog, "previewDefaults")->click();
    QCOMPARE(settings_->GetDoublePageWidePageRatio(), 1.0);
    QCOMPARE(ratio->text(), QStringLiteral("1.00"));
    QVERIFY(ratio->isEnabled());

    // Opened with the wide pages paired: not to be changed from the start.
    settings_->SetDoublePageWidePageSingle(false);
    SettingsDialog paired(*settings_, QStringLiteral("zh-TW"));
    QVERIFY(!Find<QDoubleSpinBox>(paired, "widePageRatioSpin")->isEnabled());
    QVERIFY(!Find<QLabel>(paired, "widePageRatioLabel")->isEnabled());
}

void TestSettingsDialog::preview_widePageRatio_chineseWords_asThePlanHasThem()
{
    // M27, 圖 9: 寬 ÷ 高 大於 [1.00].
    QTranslator translator;
    QVERIFY(translator.load(QStringLiteral(":/i18n/tsuzuku_zh_TW.qm")));
    QCoreApplication::installTranslator(&translator);
    const auto remove =
        qScopeGuard([&translator] { QCoreApplication::removeTranslator(&translator); });
    SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"));
    auto* words = Find<QLabel>(dialog, "widePageRatioLabel");
    QVERIFY(words != nullptr);
    QCOMPARE(words->text(), QStringLiteral("寬 ÷ 高 大於"));
    QCOMPARE(Find<QDoubleSpinBox>(dialog, "widePageRatioSpin")->text(), QStringLiteral("1.00"));
}

void TestSettingsDialog::preview_widePageRatio_eachFontSize_twoSpacesAfterTheCheckBox()
{
    // M27 工作項目 12: the threshold's words two spaces of the font from the
    // check box's text (圖 9), at every size. The layout's spacing, the same
    // at every size, put them no further apart than two words at 32 points:
    // the line read as one sentence.
    const auto restore = qScopeGuard([] { ApplyFontSize(0); });
    for (const int font_size : {0, 16, 32}) {
        ApplyFontSize(font_size);
        SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"), shortcuts_.get());
        ShowCategory(dialog, QStringLiteral("&Preview Mode"));
        const QCheckBox* wide_page = Find<QCheckBox>(dialog, "widePageSingleCheck");
        const auto* words = Find<QLabel>(dialog, "widePageRatioLabel");
        QVERIFY(wide_page != nullptr);
        QVERIFY(words != nullptr);
        QCOMPARE(words->font(), wide_page->font());  // the check box's text's
        const auto gap = [&dialog, wide_page, words] {
            return words->mapTo(&dialog, QPoint()).x() -
                   wide_page->mapTo(&dialog, QPoint(wide_page->width(), 0)).x();
        };
        // Two spaces; the layout's spacing where that is wider.
        const int two_spaces = words->fontMetrics().horizontalAdvance(QStringLiteral("  "));
        const int spacing = wide_page->parentWidget()->layout()->spacing();
        QTRY_VERIFY2(gap() == std::max(two_spaces, spacing),
                     qPrintable(QStringLiteral("font size %1: %2, two spaces %3, spacing %4")
                                    .arg(font_size)
                                    .arg(gap())
                                    .arg(two_spaces)
                                    .arg(spacing)));
    }
}

void TestSettingsDialog::preview_autoRotate_afterThePageTurnDirectionWrittenAndRestored()
{
    // M27, 圖 9 (2, 3): the three ways, in the row after the page turn
    // direction's, the last before the control bars (M27-14, the owner;
    // under the double page's before), with its note and a letter of its
    // own (mnemonics_eachCategoryInEachLanguage_eachLetterOnce()); written at once, restored to
    // not turning.
    settings_->SetAutoRotation(AutoRotation::Counterclockwise);
    SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"));
    QSignalSpy changed(&dialog, &SettingsDialog::SettingsChanged);
    QComboBox* rotate = Find<QComboBox>(dialog, "autoRotateCombo");
    QStringList items;
    for (int i = 0; i < rotate->count(); ++i) {
        items << rotate->itemText(i);
    }
    QCOMPARE(items, (QStringList{QStringLiteral("Don't Rotate"), QStringLiteral("Rotate Right 90°"),
                                 QStringLiteral("Rotate Left 90°")}));
    QCOMPARE(rotate->currentData().toInt(), static_cast<int>(AutoRotation::Counterclockwise));
    QCOMPARE(LabelOf(rotate), QStringLiteral("Auto-rotate &wide pages:"));
    const QFormLayout* form = FormOf(rotate);
    QVERIFY(form != nullptr);
    const int row = FormRow(form, Find<QComboBox>(dialog, "arrowKeysCombo")) + 1;
    QCOMPARE(FormRow(form, rotate), row);
    QCOMPARE(row, form->rowCount() - 1);  // the last: the control bars on General since M28
    const auto* note = qobject_cast<QLabel*>(rotate->parentWidget()->layout()->itemAt(1)->widget());
    QVERIFY(note != nullptr);
    QCOMPARE(
        note->text(),
        QStringLiteral("In a portrait window, a landscape page shown alone is turned to portrait"));

    rotate->setCurrentIndex(rotate->findData(static_cast<int>(AutoRotation::Clockwise)));
    QCOMPARE(settings_->GetAutoRotation(), AutoRotation::Clockwise);
    QCOMPARE(changed.count(), 1);
    Find<QPushButton>(dialog, "previewDefaults")->click();
    QCOMPARE(settings_->GetAutoRotation(), AutoRotation::None);
    QCOMPARE(rotate->currentData().toInt(), static_cast<int>(AutoRotation::None));
}

void TestSettingsDialog::preview_autoRotate_chineseNames_asTheOwnerNamedThem()
{
    // M27 (2026-12-10): in Chinese as the owner named the three, and the
    // note of 圖 9 (橫向圖片 since M33, R2-U73).
    QTranslator translator;
    QVERIFY(translator.load(QStringLiteral(":/i18n/tsuzuku_zh_TW.qm")));
    QCoreApplication::installTranslator(&translator);
    const auto remove =
        qScopeGuard([&translator] { QCoreApplication::removeTranslator(&translator); });
    SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"));
    QComboBox* rotate = Find<QComboBox>(dialog, "autoRotateCombo");
    QVERIFY(rotate != nullptr);
    QStringList items;
    for (int i = 0; i < rotate->count(); ++i) {
        items << rotate->itemText(i);
    }
    QCOMPARE(items, (QStringList{QStringLiteral("不旋轉"), QStringLiteral("向右旋轉 90°"),
                                 QStringLiteral("向左旋轉 90°")}));
    QCOMPARE(LabelOf(rotate), QStringLiteral("自動旋轉(&W)："));
    const auto* note = qobject_cast<QLabel*>(rotate->parentWidget()->layout()->itemAt(1)->widget());
    QVERIFY(note != nullptr);
    QCOMPARE(note->text(), QStringLiteral("直立的視窗中，單獨顯示的橫向圖片轉成直的"));
}

void TestSettingsDialog::preview_directionPictures_followTheReadingAndPageTurnDirections()
{
    // M26.5-03: a picture under the reading direction's note and one under
    // the page turn direction's, each as chosen; by the reading direction,
    // the page turned as the preview mode turns it (IsRightNext()), again
    // when the reading direction changes; with the tab's defaults restored.
    settings_->SetReadingDirection(ReadingDirection::LeftToRight);
    settings_->SetArrowKeyTurn(ArrowKeyTurn::ByReadingDirection);
    SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"));
    QComboBox* direction = Find<QComboBox>(dialog, "readingDirectionCombo");
    QComboBox* arrows = Find<QComboBox>(dialog, "arrowKeysCombo");
    auto* reading = Find<DirectionPicture>(dialog, "readingDirectionPicture");
    auto* turn = Find<DirectionPicture>(dialog, "pageTurnPicture");
    QVERIFY(reading != nullptr);
    QVERIFY(turn != nullptr);
    QCOMPARE(reading->GetKind(), DirectionPicture::Kind::Reading);
    QCOMPARE(turn->GetKind(), DirectionPicture::Kind::PageTurn);
    // Each under its setting's note.
    QCOMPARE(direction->parentWidget()->layout()->indexOf(reading), 2);
    QCOMPARE(arrows->parentWidget()->layout()->indexOf(turn), 2);
    QCOMPARE(turn->parentWidget()->layout()->indexOf(Find<QLabel>(dialog, "arrowKeysNote")), 1);

    QVERIFY(reading->IsLeftToRight());
    QVERIFY(!turn->IsLeftToRight());  // left to right: a right page over to the left
    Choose(direction, static_cast<int>(ReadingDirection::RightToLeft));
    QVERIFY(!reading->IsLeftToRight());
    QVERIFY(turn->IsLeftToRight());  // right to left: the left page over to the right
    Choose(arrows, static_cast<int>(ArrowKeyTurn::LeftNext));
    QVERIFY(!turn->IsLeftToRight());
    Choose(direction, static_cast<int>(ReadingDirection::LeftToRight));
    QVERIFY(reading->IsLeftToRight());
    QVERIFY(!turn->IsLeftToRight());  // not by the reading direction
    Choose(arrows, static_cast<int>(ArrowKeyTurn::RightNext));
    QVERIFY(turn->IsLeftToRight());
    Choose(direction, static_cast<int>(ReadingDirection::RightToLeft));
    QVERIFY(turn->IsLeftToRight());

    Choose(direction, static_cast<int>(ReadingDirection::LeftToRight));
    Choose(arrows, static_cast<int>(ArrowKeyTurn::LeftNext));
    Find<QPushButton>(dialog, "previewDefaults")->click();
    QVERIFY(!reading->IsLeftToRight());  // right to left
    QVERIFY(turn->IsLeftToRight());      // → the next page
}

void TestSettingsDialog::directionPicture_eachWay_fromThePageFirstToTheOther()
{
    // M26.5-03: two pages side by side; the reading direction's line starts
    // at the top of the page read first and its arrow points at the bottom
    // of the other, the page turn's arc starts on the page turned and its
    // arrow points on the side it is turned over to. As tall as a few lines
    // of the font, the pages in it.
    for (const auto kind : {DirectionPicture::Kind::Reading, DirectionPicture::Kind::PageTurn}) {
        for (const bool left_to_right : {false, true}) {
            DirectionPicture picture(kind);
            picture.SetLeftToRight(left_to_right);
            QCOMPARE(picture.IsLeftToRight(), left_to_right);
            const int lines = picture.fontMetrics().height();
            QVERIFY(picture.sizeHint().height() >= lines * 3);
            QVERIFY(picture.sizeHint().height() <= lines * 4);
            picture.resize(picture.sizeHint());
            const QRectF left = picture.GetPage(true);
            const QRectF right = picture.GetPage(false);
            QVERIFY(QRectF(picture.rect()).contains(left.united(right)));
            QCOMPARE(left.right(), right.left());
            QCOMPARE(left.size(), right.size());
            QVERIFY(left.height() > left.width());

            const QRectF first = left_to_right ? left : right;
            const QRectF other = left_to_right ? right : left;
            const QPointF start = picture.GetStart();
            const QPointF end = picture.GetEnd();
            QVERIFY2(first.contains(start),
                     qPrintable(QStringLiteral("%1, %2").arg(start.x()).arg(start.y())));
            QVERIFY2(other.contains(end),
                     qPrintable(QStringLiteral("%1, %2").arg(end.x()).arg(end.y())));
            if (kind == DirectionPicture::Kind::Reading) {
                QVERIFY(start.y() < first.center().y());
                QVERIFY(end.y() > other.center().y());
            }
        }
    }
}

void TestSettingsDialog::animation_doublePage_choosesHowTwoAnimationsSideBySidePlay()
{
    // docs/milestones/M13-double-page.md, 圖 6: after what to do when the
    // decoding cannot keep up; both at once by default.
    SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"));
    QSignalSpy changed(&dialog, &SettingsDialog::SettingsChanged);
    QComboBox* combo = Find<QComboBox>(dialog, "animationDoublePageCombo");
    QStringList items;
    for (int i = 0; i < combo->count(); ++i) {
        items << combo->itemText(i);
    }
    QCOMPARE(items,
             (QStringList{QStringLiteral("Play Both"), QStringLiteral("Play in Reading Order"),
                          QStringLiteral("Show One at a Time")}));
    QCOMPARE(combo->currentData().toInt(), static_cast<int>(DoublePageAnimation::PlayBoth));
    QStringList notes;
    for (const QLabel* label :
         CategoryPage(dialog, QStringLiteral("&Viewing"))->findChildren<QLabel*>()) {
        notes << label->text();
    }
    QVERIFY2(notes.contains(QStringLiteral("&In the double page:")), qPrintable(notes.join(u'\n')));
    QVERIFY(notes.contains(QStringLiteral(
        "When both pages of a spread are animations. In reading order: each plays a round in "
        "turn, starting with the first page.")));
    Choose(combo, static_cast<int>(DoublePageAnimation::InOrder));
    QCOMPARE(settings_->GetPreviewAnimationDoublePage(), DoublePageAnimation::InOrder);
    Choose(combo, static_cast<int>(DoublePageAnimation::Single));
    QCOMPARE(settings_->GetPreviewAnimationDoublePage(), DoublePageAnimation::Single);
    QCOMPARE(changed.count(), 2);
}

void TestSettingsDialog::preview_pageMemory_hasThreeGigabytes()
{
    // M12-06: 3072 MB between 2048 and 4096, for the page cache only.
    settings_->SetPageMemoryLimitMb(2048);
    settings_->SetThumbnailMemoryLimitMb(2048);
    SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"));
    QSlider* pages = Find<QSlider>(dialog, "pageMemorySlider");
    QTest::keyClick(pages, Qt::Key_Right);
    QCOMPARE(settings_->GetPageMemoryLimitMb(), 3072);
    QCOMPARE(Find<QLabel>(dialog, "pageMemoryValue")->text(), QStringLiteral("3072 MB"));
    QTest::keyClick(pages, Qt::Key_Right);
    QCOMPARE(settings_->GetPageMemoryLimitMb(), 4096);
    QTest::keyClick(Find<QSlider>(dialog, "thumbnailMemorySlider"), Qt::Key_Right);
    QCOMPARE(settings_->GetThumbnailMemoryLimitMb(), 4096);
}

void TestSettingsDialog::fileOperations_changes_areWrittenAndSignalled()
{
    SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"));
    QSignalSpy changed(&dialog, &SettingsDialog::SettingsChanged);
    Find<QCheckBox>(dialog, "confirmTrashCheck")->setChecked(false);
    QVERIFY(!settings_->GetConfirmMoveToTrash());
    // A program chosen (M30: added to the list), named by its file.
    dialog.SetProgramChooser(
        [](const QString&) { return std::optional(QStringLiteral("C:/Programs/viewer.exe")); });
    Find<QPushButton>(dialog, "addProgramButton")->click();
    QCOMPARE(settings_->GetExternalPrograms(),
             (QList<ExternalProgram>{
                 {QStringLiteral("viewer"), QStringLiteral("C:/Programs/viewer.exe")}}));
    Choose(Find<QComboBox>(dialog, "deleteMethodCombo"), false);  // for good
    QVERIFY(!settings_->GetUseTrash());
    QCOMPARE(changed.count(), 3);
}

void TestSettingsDialog::advanced_changes_areWrittenAndSignalled()
{
    SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"));
    QSignalSpy changed(&dialog, &SettingsDialog::SettingsChanged);
    Find<QSlider>(dialog, "readThreadsSlider")->setValue(0);  // 1
    QCOMPARE(settings_->GetReadThreadCount(), 1);
    // Automatic is the default: one thread, then automatic again.
    Find<QSlider>(dialog, "decodeThreadsSlider")->setValue(1);
    QCOMPARE(settings_->GetThreadCount(), 1);
    Find<QSlider>(dialog, "decodeThreadsSlider")->setValue(0);
    QCOMPARE(settings_->GetThreadCount(), 0);
    QCOMPARE(Find<QLabel>(dialog, "decodeThreadsValue")->text(),
             QStringLiteral("Automatic (%1)").arg(std::max(QThread::idealThreadCount(), 1)));
    Find<QSlider>(dialog, "maxMegapixelsSlider")->setValue(0);  // 10
    QCOMPARE(settings_->GetMaxImageMegapixels(), 10);
    Choose(Find<QComboBox>(dialog, "logLevelCombo"), static_cast<int>(LogLevel::Warning));
    QCOMPARE(settings_->GetLogLevel(), LogLevel::Warning);
    Find<QSlider>(dialog, "maxLogFilesSlider")->setValue(6);  // 100
    QCOMPARE(settings_->GetMaxLogFiles(), 100);
    Find<QCheckBox>(dialog, "debugOverlayCheck")->setChecked(true);
    QVERIFY(settings_->GetShowDebugOverlay());
    QCOMPARE(changed.count(), 7);
}

// viewer.search.levels (docs/milestones/M29-search-covers-sort.md, 設計重點
// 2.3, 圖 7): how far down a search of the subfolders goes.
// docs/milestones/M29-search-covers-sort.md, 設計重點 2.6 (圖 7).
void TestSettingsDialog::advanced_searchHistoryClear_clearsWhenThereIsOne()
{
    {
        SettingsDialog dialog(*settings_, QStringLiteral("en"));
        auto* clear = dialog.findChild<QPushButton*>(QStringLiteral("clearSearchHistoryButton"));
        QVERIFY(clear != nullptr);
        QVERIFY(!clear->isEnabled());  // not set
        QCOMPARE(clear->text(), QStringLiteral("Cle&ar"));
    }
    SettingsDialog dialog(*settings_, QStringLiteral("en"));
    int cleared = 0;
    dialog.SetSearchHistoryClear(false, [&cleared] { ++cleared; });
    auto* clear = dialog.findChild<QPushButton*>(QStringLiteral("clearSearchHistoryButton"));
    QVERIFY(!clear->isEnabled());  // empty
    dialog.SetSearchHistoryClear(true, [&cleared] { ++cleared; });
    QVERIFY(clear->isEnabled());
    QSignalSpy changed(&dialog, &SettingsDialog::SettingsChanged);
    clear->click();
    QCOMPARE(cleared, 1);
    QVERIFY(!clear->isEnabled());
    QCOMPARE(changed.count(), 0);  // not a setting
}

void TestSettingsDialog::advanced_searchLevels_isWrittenAndRestored()
{
    SettingsDialog dialog(*settings_, QStringLiteral("en"));
    QSignalSpy changed(&dialog, &SettingsDialog::SettingsChanged);
    auto* levels = Find<QSlider>(dialog, "searchLevelsSlider");
    QCOMPARE(Find<QLabel>(dialog, "searchLevelsValue")->text(), QStringLiteral("5 levels"));
    levels->setValue(0);
    QCOMPARE(settings_->GetSearchLevels(), 1);
    QCOMPARE(Find<QLabel>(dialog, "searchLevelsValue")->text(), QStringLiteral("1 level"));
    levels->setValue(levels->maximum());
    QCOMPARE(settings_->GetSearchLevels(), 20);
    QCOMPARE(changed.count(), 2);
    Find<QPushButton>(dialog, "thumbnailsDefaults")->click();  // Advanced's before M32.5
    QCOMPARE(settings_->GetSearchLevels(), 5);
}

void TestSettingsDialog::changes_eachSetting_loggedInTheWordsOfTheSettingsFile()
{
    // 待處理清單 M11-R1 (M15): the log says what settings.json has, not what
    // the list shows in the language of the interface.
    SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"));
    const QList<std::tuple<const char*, const char*, QVariant, const char*>> changes{
        {"themeCombo", "ui.theme", static_cast<int>(ThemePreference::System), "system"},
        {"displayModeCombo", "viewer.preview_mode.display_mode",
         static_cast<int>(DisplayMode::FitWidth), "fit_width"},
        {"readingDirectionCombo", "viewer.reading_direction",
         static_cast<int>(ReadingDirection::LeftToRight), "left_to_right"},
        {"arrowKeysCombo", "viewer.arrow_keys", static_cast<int>(ArrowKeyTurn::ByReadingDirection),
         "by_reading_direction"},  // M26.5
        {"autoRotateCombo", "viewer.preview_mode.auto_rotate",
         static_cast<int>(AutoRotation::Clockwise), "clockwise"},  // M27
        {"atLastPageCombo", "viewer.preview_mode.at_last_page", static_cast<int>(AtLastPage::Stay),
         "stay"},
        {"previousFolderPageCombo", "viewer.preview_mode.previous_folder_page",
         static_cast<int>(PreviousFolderPage::LastPage), "last_page"},  // M27-01
        {"backgroundCombo", "viewer.background", static_cast<int>(PageBackground::Kind::Gray),
         "gray"},  // M27
        {"wheelCombo", "mouse.preview_wheel", true, "zoom"},
        {"animationDoublePageCombo", "viewer.preview_mode.animation_double_page",
         static_cast<int>(DoublePageAnimation::InOrder), "in_order"},
        {"logLevelCombo", "diagnostics.log_level", static_cast<int>(LogLevel::Warning), "warning"},
        // The mouse's (M26, 實作時的決定 19).
        {"previewDoubleClickCombo", "mouse.preview_double_click",
         static_cast<int>(KeyAction::ToggleControlBars), "toggle_control_bars"},
        {"readingDoubleClickCombo", "mouse.reading_double_click", -1, "none"},
        {"previewMiddleClickCombo", "mouse.preview_middle_click",
         static_cast<int>(KeyAction::FirstImage), "first_image"},
        {"readingMiddleClickCombo", "mouse.reading_middle_click",
         static_cast<int>(KeyAction::ScrollToTop), "scroll_to_top"},
        {"previewRightClickCombo", "mouse.preview_right_click",
         static_cast<int>(KeyAction::PreviousImage), "previous_image"},
        {"readingRightClickCombo", "mouse.reading_right_click",
         static_cast<int>(KeyAction::PageDown), "page_down"},
        {"readingRightClickCombo", "mouse.reading_right_click", -1, "context_menu"},
        {"previewBackButtonCombo", "mouse.preview_back_button", -1, "none"},
        {"readingBackButtonCombo", "mouse.reading_back_button", static_cast<int>(KeyAction::GoUp),
         "go_up"},
        {"previewForwardButtonCombo", "mouse.preview_forward_button",
         static_cast<int>(KeyAction::NextImage), "next_image"},
        {"readingForwardButtonCombo", "mouse.reading_forward_button",
         static_cast<int>(KeyAction::GoForward), "go_forward"},
    };
    for (const auto& [name, key, data, text] : changes) {
        QTest::ignoreMessage(QtInfoMsg,
                             qPrintable(QStringLiteral("Setting changed: %1 = %2")
                                            .arg(QLatin1String(key), QLatin1String(text))));
        Choose(Find<QComboBox>(dialog, name), data);
    }
    // The click's layout with 1.0's switch, which 1.0.x reads: none switches
    // it off, the layout kept for when it is on again (M26, 實作時的決定 20).
    QComboBox* click = Find<QComboBox>(dialog, "clickLayoutCombo");
    QTest::ignoreMessage(QtInfoMsg, "Setting changed: mouse.preview_click_to_turn = true");
    QTest::ignoreMessage(QtInfoMsg, "Setting changed: mouse.preview_click_layout = anywhere_next");
    Choose(click, static_cast<int>(ClickLayout::AnywhereNext));
    QTest::ignoreMessage(QtInfoMsg, "Setting changed: mouse.preview_click_to_turn = false");
    Choose(click, static_cast<int>(ClickLayout::None));
    // The layout's check boxes (M28-01): checked, the bar shown.
    auto* top = Find<QCheckBox>(dialog, "layoutTopBarCheck");
    QTest::ignoreMessage(QtInfoMsg, "Setting changed: ui.layout.top_bar = auto_hide");
    top->setChecked(false);
    QTest::ignoreMessage(QtInfoMsg, "Setting changed: ui.layout.top_bar = show");
    top->setChecked(true);
    QTest::ignoreMessage(QtInfoMsg, "Setting changed: ui.layout.bottom_bar = auto_hide");
    Find<QCheckBox>(dialog, "layoutBottomBarCheck")->setChecked(false);
}

void TestSettingsDialog::advanced_crashDump_isWrittenAndRestored()
{
    // docs/milestones/M10-progress-diagnostics.md, 當機傾印: written on
    // Windows only, and only there the setting is shown.
    SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"));
    auto* check = dialog.findChild<QCheckBox*>(QStringLiteral("crashDumpCheck"));
#ifdef Q_OS_WIN
    QVERIFY(check != nullptr);
    QVERIFY(CategoryPage(dialog, QStringLiteral("&Diagnostics"))->isAncestorOf(check));
    QVERIFY(check->isChecked());
    QSignalSpy changed(&dialog, &SettingsDialog::SettingsChanged);
    check->setChecked(false);
    QVERIFY(!settings_->GetWriteCrashDump());
    QCOMPARE(changed.count(), 1);
    Find<QPushButton>(dialog, "diagnosticsDefaults")->click();  // Advanced's before M32.5
    QVERIFY(check->isChecked());
    QVERIFY(settings_->GetWriteCrashDump());
#else
    QVERIFY(check == nullptr);
#endif
}

void TestSettingsDialog::memory_estimate_followsTheSliders()
{
    // docs/milestones/M18.5-memory.md, 設定畫面: the expected use, usually and
    // at most, at once as the sliders move.
    SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"));
    ShowCategory(dialog, QStringLiteral("Performa&nce"));
    const auto shown = [&dialog](const char* name) {
        const QByteArray prefix = QByteArray("memory") + name;
        return Find<QLabel>(dialog, (prefix + "Number").constData())->text() + u' ' +
               Find<QLabel>(dialog, (prefix + "Unit").constData())->text();
    };
    QCOMPARE(shown("Usual"), QStringLiteral("448 MB"));
    QCOMPARE(shown("Most"), QStringLiteral("1.4 GB"));
    Find<QSlider>(dialog, "pageMemorySlider")->setValue(3);  // 512
    QCOMPARE(shown("Usual"), QStringLiteral("704 MB"));
    // The large images' part goes: one at the limit fits in the budget and
    // the page cache now.
    Find<QSlider>(dialog, "decodeMemorySlider")->setValue(4);  // 1024
    QCOMPARE(shown("Most"), QStringLiteral("2.2 GB"));         // 2,240 MB
}

void TestSettingsDialog::memory_mostOverTheComputersMemory_warns()
{
    // Only when at most is more than the computer has (待確認問題 15).
    SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"));
    ShowCategory(dialog, QStringLiteral("Performa&nce"));
    OpenDetails(dialog);
    auto* view = dialog.findChild<MemoryUsageView*>();
    QVERIFY(view != nullptr);
    view->SetComputerMemory(qint64(2) << 30);
    QCOMPARE(Find<QLabel>(dialog, "memoryComputerNumber")->text(), QStringLiteral("2"));
    QVERIFY(!Find<QWidget>(dialog, "memoryWarning")->isVisible());  // 1.4 GB at most
    Find<QSlider>(dialog, "pageMemorySlider")->setValue(7);         // 4096
    QVERIFY(Find<QWidget>(dialog, "memoryWarning")->isVisible());
    // Taller with it: the rows below move down (its legend went over its
    // note, the box over the next row).
    const auto bottom = [&dialog](const QWidget* widget) {
        return widget->mapTo(&dialog, QPoint(0, widget->height())).y();
    };
    QTRY_VERIFY(view->height() >= view->heightForWidth(view->width()));
    QTRY_VERIFY(bottom(view) <=
                Find<QWidget>(dialog, "thumbnailMemorySlider")->mapTo(&dialog, QPoint()).y());
    QVERIFY2(Find<QLabel>(dialog, "memoryWarningText")->text().contains(QStringLiteral("2 GB")),
             qPrintable(Find<QLabel>(dialog, "memoryWarningText")->text()));
    Find<QSlider>(dialog, "pageMemorySlider")->setValue(2);  // 256
    QVERIFY(!Find<QWidget>(dialog, "memoryWarning")->isVisible());
}

void TestSettingsDialog::memory_newSliders_writeTheSettings()
{
    // The solid archives' cache and the decoding memory (M18.5).
    SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"));
    QSignalSpy changed(&dialog, &SettingsDialog::SettingsChanged);
    QCOMPARE(Find<QLabel>(dialog, "archiveMemoryValue")->text(), QStringLiteral("256 MB"));
    QCOMPARE(Find<QLabel>(dialog, "decodeMemoryValue")->text(), QStringLiteral("128 MB"));
    Find<QSlider>(dialog, "archiveMemorySlider")->setValue(4);  // 1024
    QCOMPARE(settings_->GetArchiveMemoryLimitMb(), 1024);
    Find<QSlider>(dialog, "decodeMemorySlider")->setValue(0);  // 64
    QCOMPARE(settings_->GetDecodeMemoryLimitMb(), 64);
    QCOMPARE(changed.count(), 2);
}

void TestSettingsDialog::performance_imageSizeLimit_lastInAGroupOfItsOwn()
{
    // With the memory settings since M18.5 (待確認問題 14): it decides the
    // large images' part of the statistics. Under the details since M32, in
    // a group of its own: no preset sets it (docs/milestones/
    // M32-performance-settings.md, 待確認問題 2 的 (3)).
    SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"));
    ShowCategory(dialog, QStringLiteral("Performa&nce"));
    OpenDetails(dialog);
    const auto top = [&dialog](const char* name) {
        return Find<QWidget>(dialog, name)->mapTo(&dialog, QPoint()).y();
    };
    QVERIFY(top("presetCustomRadio") < top("memoryBar"));
    QVERIFY(top("memoryBar") < top("thumbnailMemorySlider"));
    QVERIFY(top("framesAtOnceSlider") < top("maxMegapixelsSlider"));
    QCOMPARE(GroupOf(Find<QWidget>(dialog, "maxMegapixelsSlider")), QStringLiteral("Images"));
}

void TestSettingsDialog::performance_presets_fourWithTheirNotesTheValuesOneChecked()
{
    // docs/milestones/M32-performance-settings.md, 待確認問題 2, 實作時的決定
    // 1 (the mock-up B): four buttons, what each is for beside it; checked,
    // the one the values are (not kept: an older version's file, or values
    // changed by hand, show what they are).
    const QList<const char*> names{"presetSaveMemoryRadio", "presetStandardRadio",
                                   "presetHighPerformanceRadio", "presetCustomRadio"};
    {
        SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"));
        QStringList texts;
        for (const char* name : names) {
            texts << Find<QRadioButton>(dialog, name)->text();
        }
        QCOMPARE(texts,
                 (QStringList{QStringLiteral("Save Memory"), QStringLiteral("Standard"),
                              QStringLiteral("High Performance"), QStringLiteral("Custom")}));
        QVERIFY(Find<QRadioButton>(dialog, "presetStandardRadio")->isChecked());
        QCOMPARE(LabelOf(Find<QWidget>(dialog, "presetSaveMemoryRadio")),
                 QStringLiteral("Pre&set:"));
        ShowCategory(dialog, QStringLiteral("Performa&nce"));
        // Each note beside its button, at the top of its row; the notes in a
        // column.
        QStringList notes;
        QSet<int> lefts;
        for (const QLabel* note :
             Find<QRadioButton>(dialog, names.first())->parentWidget()->findChildren<QLabel*>()) {
            QVERIFY(IsNote(note));
            notes << note->text();
            lefts << note->x();
        }
        QCOMPARE(notes.size(), names.size());
        QCOMPARE(lefts.size(), 1);
        for (const char* name : names) {
            const QRadioButton* button = Find<QRadioButton>(dialog, name);
            QVERIFY2(button->x() + button->width() <= *lefts.cbegin(), name);
        }
        QCOMPARE(notes.first(), QStringLiteral("For a computer with little memory, or with other "
                                               "large programs open."));
        QCOMPARE(notes.last(), QStringLiteral("As set in the details below."));
    }
    SetValues(*settings_, PresetValues(PerformancePreset::HighPerformance));
    {
        SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"));
        QVERIFY(Find<QRadioButton>(dialog, "presetHighPerformanceRadio")->isChecked());
    }
    settings_->SetPageMemoryLimitMb(2048);  // no preset's
    SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"));
    QVERIFY(Find<QRadioButton>(dialog, "presetCustomRadio")->isChecked());
}

void TestSettingsDialog::performance_presetChosen_itsValuesShownAndAppliedTogether()
{
    // Applied together (SettingsChanged() once): the pages' cache emptied
    // once, not for each value.
    SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"));
    QSignalSpy changed(&dialog, &SettingsDialog::SettingsChanged);
    Find<QRadioButton>(dialog, "presetHighPerformanceRadio")->click();
    QCOMPARE(changed.count(), 1);
    QCOMPARE(ValuesOf(*settings_), PresetValues(PerformancePreset::HighPerformance));
    QCOMPARE(Find<QLabel>(dialog, "thumbnailMemoryValue")->text(), QStringLiteral("512 MB"));
    QCOMPARE(Find<QLabel>(dialog, "pageMemoryValue")->text(), QStringLiteral("1024 MB"));
    QCOMPARE(Find<QLabel>(dialog, "preloadPagesValue")->text(), QStringLiteral("6"));
    QCOMPARE(Find<QLabel>(dialog, "readThreadsValue")->text(), QStringLiteral("4"));
    QCOMPARE(Find<QSlider>(dialog, "pageMemorySlider")->value(), 4);  // the step of 1024
    // What it makes the program take, at once.
    QCOMPARE(Find<QLabel>(dialog, "memoryUsualNumber")->text(), QStringLiteral("1.6"));
    QCOMPARE(Find<QLabel>(dialog, "memoryUsualUnit")->text(), QStringLiteral("GB"));
    QVERIFY(Find<QRadioButton>(dialog, "presetHighPerformanceRadio")->isChecked());
    // Again: nothing changes.
    Find<QRadioButton>(dialog, "presetHighPerformanceRadio")->click();
    QCOMPARE(changed.count(), 1);
    Find<QRadioButton>(dialog, "presetSaveMemoryRadio")->click();
    QCOMPARE(changed.count(), 2);
    QCOMPARE(ValuesOf(*settings_), PresetValues(PerformancePreset::SaveMemory));
    QCOMPARE(Find<QLabel>(dialog, "framesAtOnceValue")->text(), QStringLiteral("1"));
    QCOMPARE(settings_->GetMaxImageMegapixels(), 100);  // no preset's
}

void TestSettingsDialog::performance_valueChanged_showsThePresetOfTheValues()
{
    // The owner 2026-12-04: a value changed shows Custom; back to a preset's
    // values, that preset.
    SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"));
    QSlider* pages = Find<QSlider>(dialog, "pageMemorySlider");
    pages->setValue(3);  // 512
    QVERIFY(Find<QRadioButton>(dialog, "presetCustomRadio")->isChecked());
    pages->setValue(2);  // 256, Standard's
    QVERIFY(Find<QRadioButton>(dialog, "presetStandardRadio")->isChecked());
    Find<QSlider>(dialog, "maxMegapixelsSlider")->setValue(4);  // 200: no preset's
    QVERIFY(Find<QRadioButton>(dialog, "presetStandardRadio")->isChecked());
}

void TestSettingsDialog::performance_details_foldedUnlessCustomTheDialogAsTall()
{
    // 實作時的決定 1: folded; open when the values are no preset's, once the
    // dialog is fitted: as tall either way, the page scrolls.
    SettingsDialog folded(*settings_, QStringLiteral("zh-TW"));
    ShowCategory(folded, QStringLiteral("Performa&nce"));
    QVERIFY(!Find<QSlider>(folded, "thumbnailMemorySlider")->isVisible());
    QVERIFY(Find<QSlider>(folded, "maxMegapixelsSlider")->isVisible());
    QCOMPARE(Find<QToolButton>(folded, "performanceDetailsButton")->arrowType(), Qt::RightArrow);
    const QSize size = folded.size();
    folded.hide();

    settings_->SetPageMemoryLimitMb(512);
    SettingsDialog open(*settings_, QStringLiteral("zh-TW"));
    ShowCategory(open, QStringLiteral("Performa&nce"));
    QVERIFY(Find<QSlider>(open, "thumbnailMemorySlider")->isVisible());
    QCOMPARE(Find<QToolButton>(open, "performanceDetailsButton")->arrowType(), Qt::DownArrow);
    QCOMPARE(open.size(), size);
}

void TestSettingsDialog::performance_detailsFoldedOrOpen_theOtherRowsStayInPlace()
{
    // M32-01 (the owner, the first delivery): the labels' column as wide as
    // the widest label of the page, the folded ones too; it was the widest
    // shown, wider with the details open, the presets and the image size
    // limit moving to the right.
    SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"));
    ShowCategory(dialog, QStringLiteral("Performa&nce"));
    const auto left = [&dialog](const char* name) {
        return Find<QWidget>(dialog, name)->mapTo(&dialog, QPoint()).x();
    };
    const int preset = left("presetStandardRadio");
    const int pixels = left("maxMegapixelsSlider");
    OpenDetails(dialog);
    QCOMPARE(left("presetStandardRadio"), preset);
    QCOMPARE(left("maxMegapixelsSlider"), pixels);
    QCOMPARE(left("thumbnailMemorySlider"), pixels);  // the details' with them
}

void TestSettingsDialog::performance_presets_rightAfterTheirLabel()
{
    // M32-03 (the owner, the third delivery): the presets right after their
    // label, a row of their own, not at the labels' column, which the
    // details' long labels make wide (M32-01 left a wide gap after it).
    SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"));
    ShowCategory(dialog, QStringLiteral("Performa&nce"));
    QCoreApplication::sendPostedEvents(nullptr, QEvent::LayoutRequest);
    auto* first = Find<QRadioButton>(dialog, "presetSaveMemoryRadio");
    QVERIFY(first != nullptr);
    const QLabel* label = nullptr;
    for (const QLabel* each : dialog.findChildren<QLabel*>()) {
        if (each->buddy() != nullptr && each->buddy()->isAncestorOf(first)) {
            label = each;
        }
    }
    QVERIFY(label != nullptr);
    QCOMPARE(label->text(), QStringLiteral("Pre&set:"));
    const int label_text_right = label->mapTo(&dialog, QPoint(label->sizeHint().width(), 0)).x();
    const int first_left = first->mapTo(&dialog, QPoint()).x();
    QVERIFY2(first_left - label_text_right < dialog.fontMetrics().height(),
             qPrintable(QStringLiteral("%1, %2").arg(label_text_right).arg(first_left)));
    // Level with the first, as the other rows' labels with their controls.
    QVERIFY(std::abs(label->mapTo(&dialog, label->rect().center()).y() -
                     first->mapTo(&dialog, first->rect().center()).y()) <= 1);
}

void TestSettingsDialog::performance_custom_opensTheDetails()
{
    SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"));
    ShowCategory(dialog, QStringLiteral("Performa&nce"));
    QSignalSpy changed(&dialog, &SettingsDialog::SettingsChanged);
    Find<QRadioButton>(dialog, "presetCustomRadio")->click();
    QVERIFY(Find<QSlider>(dialog, "thumbnailMemorySlider")->isVisible());
    QCOMPARE(changed.count(), 0);  // its values are as they are
}

void TestSettingsDialog::performance_detailsTitle_clickedOrItsKey_foldsAndOpens()
{
    SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"));
    ShowCategory(dialog, QStringLiteral("Performa&nce"));
    auto* button = Find<QToolButton>(dialog, "performanceDetailsButton");
    auto* title =
        button->parentWidget()->findChild<QLabel*>(QStringLiteral("settingsSectionTitle"));
    QVERIFY(title != nullptr);
    QCOMPARE(title->text(), QStringLiteral("Detai&ls"));
    QTest::mouseClick(title, Qt::LeftButton);
    QCOMPARE(button->arrowType(), Qt::DownArrow);
    QVERIFY(Find<QSlider>(dialog, "thumbnailMemorySlider")->isVisible());
    QTest::mouseClick(button, Qt::LeftButton);
    QCOMPARE(button->arrowType(), Qt::RightArrow);
    QVERIFY(!Find<QSlider>(dialog, "thumbnailMemorySlider")->isVisible());
#ifdef Q_OS_APPLE
    // No letters on Apple's platforms (qkeysequence.cpp, qt_sequence_no_mnemonics).
    QVERIFY(QKeySequence::mnemonic(title->text()).isEmpty());
#else
    dialog.activateWindow();
    QVERIFY(QTest::qWaitForWindowActive(&dialog));
    QTest::keyClick(&dialog, Qt::Key_L, Qt::AltModifier);
    QTRY_COMPARE(button->arrowType(), Qt::DownArrow);  // a label's key presses its button
#endif
}

void TestSettingsDialog::performance_presetsLabel_itsKeyGoesToTheCheckedWithoutChoosing()
{
    // A label's key presses the button it goes to: to the box around the
    // presets, which passes the focus to the one checked, none pressed.
#ifdef Q_OS_APPLE
    QVERIFY(QKeySequence::mnemonic(QStringLiteral("Pre&set:")).isEmpty());
#else
    SetValues(*settings_, PresetValues(PerformancePreset::HighPerformance));
    SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"));
    ShowCategory(dialog, QStringLiteral("Performa&nce"));
    dialog.activateWindow();
    QVERIFY(QTest::qWaitForWindowActive(&dialog));
    QSignalSpy changed(&dialog, &SettingsDialog::SettingsChanged);
    QSignalSpy pressed(Find<QRadioButton>(dialog, "presetSaveMemoryRadio"),
                       &QAbstractButton::clicked);
    Categories(dialog)->setFocus();
    QTest::keyClick(&dialog, Qt::Key_S, Qt::AltModifier);
    QTRY_COMPARE(QApplication::focusWidget(),
                 static_cast<QWidget*>(Find<QRadioButton>(dialog, "presetHighPerformanceRadio")));
    QVERIFY(!pressed.wait(300));  // a press would come after a moment (animateClick())
    QCOMPARE(changed.count(), 0);
    QVERIFY(Find<QRadioButton>(dialog, "presetHighPerformanceRadio")->isChecked());
#endif
}

void TestSettingsDialog::performance_framesAtOnce_automaticByTheDecodingThreads()
{
    // 同時解碼, automatic: a third of the processors, 1 to 4, no more than the
    // decoding threads (AnimationPlayer::FramesAtOnceFor()); the dialog said
    // the processors' count alone (docs/milestones/
    // M32-performance-settings.md, 現況 7).
    settings_->SetThreadCount(1);
    SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"));
    const int processors = std::max(QThread::idealThreadCount(), 1);
    QCOMPARE(
        Find<QLabel>(dialog, "framesAtOnceValue")->text(),
        QStringLiteral("Automatic (%1)").arg(AnimationPlayer::FramesAtOnceFor(0, processors, 1)));
    Find<QSlider>(dialog, "decodeThreadsSlider")->setValue(0);  // automatic: the processors
    QCOMPARE(Find<QLabel>(dialog, "framesAtOnceValue")->text(),
             QStringLiteral("Automatic (%1)")
                 .arg(AnimationPlayer::FramesAtOnceFor(0, processors, processors)));
}

void TestSettingsDialog::performance_details_namedForWhatTheyDo()
{
    // R2-U22 (docs/milestones/M32-performance-settings.md, 現況 2): named for
    // what they do, not for how; the letters, each once on the page with the
    // tabs' (mnemonics_eachCategoryInEachLanguage_eachLetterOnce()).
    SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"));
    const QList<std::pair<const char*, QString>> labels{
        {"thumbnailMemorySlider", QStringLiteral("T&humbnail memory:")},
        {"pageMemorySlider", QStringLiteral("Page mem&ory:")},
        {"archiveMemorySlider", QStringLiteral("Solid archive memor&y:")},
        {"decodeMemorySlider", QStringLiteral("Memory for images &being prepared:")},
        {"preloadPagesSlider", QStringLiteral("Pages read ah&ead:")},
        {"readThreadsSlider", QStringLiteral("Files read at on&ce:")},
        {"decodeThreadsSlider", QStringLiteral("&Images prepared at once:")},
        {"framesAtOnceSlider", QStringLiteral("&Animation frames prepared at once:")},
        {"maxMegapixelsSlider", QStringLiteral("Image si&ze limit:")},
    };
    for (const auto& [name, label] : labels) {
        QCOMPARE(LabelOf(Find<QWidget>(dialog, name)), label);
    }
    // R2-U23: the expected use's note in plainer words.
    QStringList notes;
    for (const QLabel* note :
         CategoryPage(dialog, QStringLiteral("Performa&nce"))->findChildren<QLabel*>()) {
        notes << note->text();
    }
    QVERIFY2(notes.contains(QStringLiteral("The hatched parts are taken only for a while, mostly "
                                           "when reading archives or large images: At most "
                                           "counts them, Usually does not.")),
             qPrintable(notes.join(u'\n')));
}

void TestSettingsDialog::page_roomForTheScrollBar_besideTheSettingsOnBothSides()
{
    // docs/milestones/M30-startup-history.md, M30-13: on every page, room
    // as wide as the scroll bar under the mouse on either side of the
    // settings, whether the page scrolls or not: the bar drawn over the page
    // is never over a setting, and nothing moves as it comes and goes.
    // "Restore Defaults" lines up with the settings' right; the shortcuts'
    // tab with the other pages.
    const int room = OverlayScrollBar::kRoom;
    ApplyTheme(ThemePreference::Dark);  // the program's style: its scroll bars
    const auto restore = qScopeGuard([] { ApplyFontSize(0); });
    for (const int font_size : {0, 32}) {
        ApplyFontSize(font_size);
        SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"), shortcuts_.get());
        ShowCategory(dialog, QStringLiteral("&General"));
        CategoryList* tabs = Categories(dialog);
        int left = -1;  // the settings' edges in a page
        int right = -1;
        for (int i = 0; i < tabs->CategoryCount(); ++i) {
            tabs->SetCurrentCategory(i);
            QWidget* page = Pages(dialog)->widget(i);
            auto* scroll = page->findChild<QScrollArea*>(QString(), Qt::FindDirectChildrenOnly);
            if (scroll == nullptr ||
                page == CategoryPage(dialog, QStringLiteral("&Keyboard Shortcuts"))) {
                continue;  // the shortcuts', below (in a scroll area since M31.5)
            }
            const QWidget* content = scroll->widget();
            const QWidget* viewport = scroll->viewport();
            // Within the content, as wide as the page shows it (wider only
            // where the screen leaves the dialog narrower than its settings).
            const auto within = [&](QString* out) {
                for (const QWidget* widget :
                     content->findChildren<QWidget*>(QString(), Qt::FindDirectChildrenOnly)) {
                    if (!widget->isVisibleTo(content)) {
                        continue;
                    }
                    const QRect rect = widget->geometry();
                    if (rect.left() < room || rect.right() >= content->width() - room) {
                        *out = QStringLiteral("%1 %2: %3..%4 of %5")
                                   .arg(tabs->CategoryName(i), widget->metaObject()->className())
                                   .arg(rect.left())
                                   .arg(rect.right())
                                   .arg(content->width());
                        return false;
                    }
                }
                return true;
            };
            QString out;
            QTRY_VERIFY2(within(&out),
                         qPrintable(QStringLiteral("%1 pt, %2").arg(font_size).arg(out)));
            QPushButton* restore_button = nullptr;
            for (QPushButton* button : page->findChildren<QPushButton*>()) {
                if (button->property("restoresItsPage").toBool()) {
                    restore_button = button;
                }
            }
            QVERIFY(restore_button != nullptr);
            QCOMPARE(restore_button->geometry().right(), scroll->geometry().right() - room);
            left = scroll->geometry().left() + room;
            right = scroll->geometry().right() - room;
            if (scroll->verticalScrollBar()->maximum() > 0) {
                // Its bar in the room, at its widest.
                const auto* bar = scroll->findChild<OverlayScrollBar*>(
                    QStringLiteral("overlayVerticalScrollBar"));
                QVERIFY(bar != nullptr);
                QVERIFY(bar->mapTo(viewport, QPoint(0, 0)).x() >= viewport->width() - room);
            }
        }
        QVERIFY(left > 0);
        QWidget* shortcuts = CategoryPage(dialog, QStringLiteral("&Keyboard Shortcuts"));
        tabs->SetCurrentCategory(Pages(dialog)->indexOf(shortcuts));
        const QWidget* search = Find<QWidget>(dialog, "shortcutSearch");
        const QWidget* reset_all = Find<QWidget>(dialog, "shortcutResetAll");
        QTRY_COMPARE(search->mapTo(shortcuts, QPoint(0, 0)).x(), left);
        QCOMPARE(reset_all->mapTo(shortcuts, QPoint(reset_all->width() - 1, 0)).x(), right);
    }
}

void TestSettingsDialog::page_rowGrows_everyRowAsTallAsItNeeds()
{
    // QFormLayout keeps the rows' heights for two widths in one list: the
    // width it has, and its size hint's. Asked for its size hint (the
    // dialog's layout asks), it has the other width's; when only the page's
    // height changed after, the rows were placed at those heights: the
    // expected use of memory, taller with its warning, was cut off, a note
    // below it too tall (M18.5, Qt 6.12). The page is not as wide as its
    // form would be (the dialog is wider or narrower): the two widths differ.
    SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"));
    // On Advanced until M18.5-03, Memory until M32; the details open.
    ShowCategory(dialog, QStringLiteral("Performa&nce"));
    OpenDetails(dialog);
    QWidget* content =
        CategoryPage(dialog, QStringLiteral("Performa&nce"))->findChild<QScrollArea*>()->widget();
    const auto* form = qobject_cast<const QFormLayout*>(content->layout()->itemAt(0)->layout());
    QVERIFY(form != nullptr);
    QVERIFY(content->width() != form->sizeHint().width());
    // The first item, by its row, with less height than it needs at its
    // width; none, empty.
    const auto short_row = [form] {
        for (int row = 0; row < form->rowCount(); ++row) {
            for (const auto role :
                 {QFormLayout::LabelRole, QFormLayout::FieldRole, QFormLayout::SpanningRole}) {
                const QLayoutItem* item = form->itemAt(row, role);
                if (item == nullptr || item->isEmpty()) {
                    continue;
                }
                const QRect geometry = item->geometry();
                const int needed = item->hasHeightForWidth()
                                       ? item->heightForWidth(geometry.width())
                                       : item->minimumSize().height();
                if (geometry.height() < needed) {
                    return QStringLiteral("row %1: %2 < %3")
                        .arg(row)
                        .arg(geometry.height())
                        .arg(needed);
                }
            }
        }
        return QString();
    };
    QVERIFY2(short_row().isEmpty(), qPrintable(short_row()));
    auto* view = dialog.findChild<MemoryUsageView*>();
    QVERIFY(view != nullptr);
    view->SetComputerMemory(qint64(1) << 30);  // 1.4 GB at most
    QVERIFY(Find<QWidget>(dialog, "memoryWarning")->isVisible());
    QTRY_VERIFY2(short_row().isEmpty(), qPrintable(short_row()));
}

void TestSettingsDialog::advanced_filenameEncoding_showsAndWritesTheSetting()
{
    // Names in archives (docs/milestones/M9-zip-cbz.md, 檔名的編碼).
    settings_->SetFallbackFilenameEncoding(FilenameDecoder::Encoding::Big5);
    SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"));
    QCOMPARE(Find<QComboBox>(dialog, "filenameEncodingCombo")->currentData().toInt(),
             int(FilenameDecoder::Encoding::Big5));
    QVERIFY(Find<QCheckBox>(dialog, "detectEncodingCheck")->isChecked());  // the default
    QSignalSpy changed(&dialog, &SettingsDialog::SettingsChanged);
    Choose(Find<QComboBox>(dialog, "filenameEncodingCombo"), int(FilenameDecoder::Encoding::Gbk));
    QCOMPARE(settings_->GetFallbackFilenameEncoding(), FilenameDecoder::Encoding::Gbk);
    Find<QCheckBox>(dialog, "detectEncodingCheck")->setChecked(false);
    QVERIFY(!settings_->GetDetectFilenameEncoding());
    QCOMPARE(changed.count(), 2);
    // Korean too (M17-03).
    Choose(Find<QComboBox>(dialog, "filenameEncodingCombo"), int(FilenameDecoder::Encoding::EucKr));
    QCOMPARE(settings_->GetFallbackFilenameEncoding(), FilenameDecoder::Encoding::EucKr);
}

void TestSettingsDialog::notes_cachesAndOverlay_sayWhatTheyAreFor()
{
    // M8, 圖 2: the two caches told apart (together on Advanced since M15, on
    // the memory's own tab since M18.5-03; the reading mode keeps pages too),
    // and the overlay's key.
    SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"));
    QCOMPARE(Find<QSlider>(dialog, "thumbnailMemorySlider")->value(), 1);  // 128, the default
    QCOMPARE(Find<QLabel>(dialog, "pageMemoryValue")->text(), QStringLiteral("256 MB"));
    QCOMPARE(Find<QLabel>(dialog, "preloadPagesValue")->text(), QStringLiteral("3"));
    QStringList notes;
    for (const QLabel* label : dialog.findChildren<QLabel*>()) {
        notes << label->text();
    }
    QVERIFY(
        notes.contains(QStringLiteral("Thumbnails in the thumbnail mode and on the page slider.")));
    QVERIFY(notes.contains(
        QStringLiteral("Pages and animation frames kept in the preview and the reading modes.")));
    QVERIFY(notes.contains(QStringLiteral("On each side of the page shown; 0 for none.")));
    // No key by default since M32 (R2-U90); the reading mode shows it too.
    QVERIFY2(
        notes.contains(QStringLiteral("What each page takes, in the preview and reading modes.")),
        qPrintable(notes.join(u'\n')));
    QVERIFY(!Find<QCheckBox>(dialog, "debugOverlayCheck")->isChecked());
}

void TestSettingsDialog::notes_overlayKeyChangedOnItsTab_sayTheNewKey()
{
    // M23 (the full review): the overlay's note said its key as the dialog
    // opened; changed on the shortcuts' tab, it said the old one.
    SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"), shortcuts_.get());
    const QLabel* note = Find<QLabel>(dialog, "debugOverlayNote");
    QVERIFY(note != nullptr);
    SelectShortcut(dialog, QStringLiteral("Performance Information (Debugging)"));
    const QKeySequence key(Qt::CTRL | Qt::ALT | Qt::Key_F9);
    Record(dialog, key);
    QCOMPARE(shortcuts_->GetShortcut(KeyContext::Global, KeyAction::ToggleDebugOverlay), key);
    QCOMPARE(note->text(),
             QStringLiteral("%1: what each page takes, in the preview and reading modes.")
                 .arg(Native(key)));
    ClearButton(dialog, 1)->click();
    QCOMPARE(note->text(),
             QStringLiteral("What each page takes, in the preview and reading modes."));
}

void TestSettingsDialog::advanced_diagnostics_namedForWhatTheyDo()
{
    // R2-U24, R2-U25 (docs/milestones/M32-performance-settings.md): in words,
    // not the tools' names (the debug overlay, a crash dump).
    SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"));
    QCOMPARE(Find<QCheckBox>(dialog, "debugOverlayCheck")->text(),
             QStringLiteral("Show performance &information"));
    QCOMPARE(LabelOf(Find<QWidget>(dialog, "debugOverlayCheck")), QStringLiteral("Debugging:"));
#ifdef Q_OS_WIN
    QCOMPARE(Find<QCheckBox>(dialog, "crashDumpCheck")->text(),
             QStringLiteral("&Write diagnostic data (a crash dump)"));
#endif
}

void TestSettingsDialog::notes_readingKeysChanged_sayTheNewKeys()
{
    // M23 (the full review): the reading mode's width note said M, Ctrl+=
    // and Ctrl+- whatever the keys were. It says those of the switch of the
    // display mode, zooming in and out, as they are; without them, the
    // toolbar only.
    SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"), shortcuts_.get());
    const QLabel* note = Find<QLabel>(dialog, "readingWidthNote");
    QVERIFY(note != nullptr);
    // Zooming's global since M26.5.
    const auto keys = [this](const QKeySequence& switch_mode) {
        return QStringList{Native(switch_mode),
                           Native(shortcuts_->GetShortcut(KeyContext::Global, KeyAction::ZoomIn)),
                           Native(shortcuts_->GetShortcut(KeyContext::Global, KeyAction::ZoomOut))}
            .join(QStringLiteral(", "));
    };
    const QString limits = QStringLiteral(
        "100% is the window width, or the limit when the window is wider (100 "
        "to 20000 pixels). ");
    QCOMPARE(
        note->text(),
        limits +
            QStringLiteral("The toolbar and %1 change these.").arg(keys(QKeySequence(Qt::Key_M))));
    QVERIFY(shortcuts_->SetShortcuts(KeyContext::ReadingMode, KeyAction::SwitchDisplayMode,
                                     {QKeySequence(Qt::Key_F9)}));
    QCOMPARE(
        note->text(),
        limits +
            QStringLiteral("The toolbar and %1 change these.").arg(keys(QKeySequence(Qt::Key_F9))));
    QVERIFY(shortcuts_->SetShortcuts(KeyContext::Global, KeyAction::ZoomIn,
                                     {QKeySequence(Qt::Key_F7)}));
    QVERIFY(note->text().contains(Native(QKeySequence(Qt::Key_F7))));
    QCOMPARE(
        note->text(),
        limits +
            QStringLiteral("The toolbar and %1 change these.").arg(keys(QKeySequence(Qt::Key_F9))));
    QVERIFY(shortcuts_->SetShortcuts(KeyContext::ReadingMode, KeyAction::SwitchDisplayMode, {}));
    for (const KeyAction action : {KeyAction::ZoomIn, KeyAction::ZoomOut}) {
        QVERIFY(shortcuts_->SetShortcuts(KeyContext::Global, action, {}));
    }
    QCOMPARE(note->text(), limits + QStringLiteral("The toolbar changes these."));
}

void TestSettingsDialog::notes_arrowKeysChanged_sayTheFirstKeysOfTheirActions()
{
    // M26.5, 圖 2 (2): the arrow keys' note says the first key of each
    // action the setting is for, as they are (設計重點 5): recorded on the
    // shortcuts' tab or changed in the manager; none in the place of one
    // without a key, and no keys when neither has one.
    SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"), shortcuts_.get());
    const QLabel* note = Find<QLabel>(dialog, "arrowKeysNote");
    QVERIFY(note != nullptr);
    const QString names =
        QStringLiteral("Applies to “Turn Page Left to Right” and “Turn Page Right to Left”");
    const auto with_keys = [&names](const QString& right, const QString& left) {
        return names + QStringLiteral(" (%1, %2)").arg(right, left);
    };
    const QString right = Native(QKeySequence(Qt::Key_Right));
    const QString left = Native(QKeySequence(Qt::Key_Left));
    QCOMPARE(note->text(), with_keys(right, left));

    SelectShortcut(dialog, ShortcutItemIn(dialog, QStringLiteral("Preview Mode"),
                                          QStringLiteral("Turn Page Left to Right")));
    Record(dialog, QKeySequence(Qt::Key_J));  // over its only key
    QCOMPARE(note->text(), with_keys(QStringLiteral("J"), left));
    Record(dialog, QKeySequence(Qt::Key_K), 2);  // a second key: the first said
    QCOMPARE(shortcuts_->GetShortcuts(KeyContext::PreviewMode, KeyAction::TurnPageRight).size(), 2);
    QCOMPARE(note->text(), with_keys(QStringLiteral("J"), left));

    QVERIFY(shortcuts_->SetShortcuts(KeyContext::PreviewMode, KeyAction::TurnPageLeft, {}));
    QCOMPARE(note->text(), with_keys(QStringLiteral("J"), QStringLiteral("none")));
    QVERIFY(shortcuts_->SetShortcuts(KeyContext::PreviewMode, KeyAction::TurnPageRight, {}));
    QCOMPARE(note->text(), names);
    QVERIFY(shortcuts_->SetShortcuts(KeyContext::PreviewMode, KeyAction::TurnPageLeft,
                                     {QKeySequence(Qt::Key_Left)}));
    QCOMPARE(note->text(), with_keys(QStringLiteral("none"), left));
}

void TestSettingsDialog::slider_dragging_appliesOnlyOnRelease()
{
    SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"));
    QSignalSpy changed(&dialog, &SettingsDialog::SettingsChanged);
    QSlider* slider = Find<QSlider>(dialog, "thumbnailSizeSlider");
    slider->setSliderDown(true);
    slider->setSliderPosition(7);  // 320
    QCOMPARE(Find<QLabel>(dialog, "thumbnailSizeValue")->text(), QStringLiteral("320 pixels"));
    QCOMPARE(settings_->GetThumbnailSize(), 200);
    QCOMPARE(changed.count(), 0);
    slider->setSliderDown(false);
    QCOMPARE(settings_->GetThumbnailSize(), 320);
    QCOMPARE(changed.count(), 1);
}

void TestSettingsDialog::slider_valueBetweenStepsDraggedAwayAndBack_showsTheSetting()
{
    // M23 (the full review): 150 (settings.json edited) is between the
    // steps, the slider at 160. Dragged away and back to 160, let go: the
    // setting stays 150, and so does its text (it said 160).
    settings_->SetThumbnailSize(150);
    SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"));
    QSlider* slider = Find<QSlider>(dialog, "thumbnailSizeSlider");
    const QLabel* value = Find<QLabel>(dialog, "thumbnailSizeValue");
    QCOMPARE(value->text(), QStringLiteral("150 pixels"));
    QCOMPARE(slider->value(), 4);  // 160
    slider->setSliderDown(true);
    slider->setSliderPosition(5);
    QCOMPARE(value->text(), QStringLiteral("200 pixels"));
    slider->setSliderPosition(4);
    slider->setSliderDown(false);
    QCOMPARE(settings_->GetThumbnailSize(), 150);
    QCOMPARE(value->text(), QStringLiteral("150 pixels"));
}

void TestSettingsDialog::slider_keyboard_appliesAtOnce()
{
    SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"));
    QSlider* slider = Find<QSlider>(dialog, "thumbnailSizeSlider");
    QTest::keyClick(slider, Qt::Key_Right);
    QCOMPARE(settings_->GetThumbnailSize(), 256);
    QCOMPARE(Find<QLabel>(dialog, "thumbnailSizeValue")->text(), QStringLiteral("256 pixels"));
}

void TestSettingsDialog::slider_valueBetweenSteps_isShownUntilMoved()
{
    settings_->SetThumbnailSize(150);  // edited in settings.json
    SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"));
    QSlider* slider = Find<QSlider>(dialog, "thumbnailSizeSlider");
    QCOMPARE(slider->value(), 4);  // 160, the nearest step
    QCOMPARE(Find<QLabel>(dialog, "thumbnailSizeValue")->text(), QStringLiteral("150 pixels"));
    QCOMPARE(settings_->GetThumbnailSize(), 150);
    QTest::keyClick(slider, Qt::Key_Right);
    QCOMPARE(settings_->GetThumbnailSize(), 200);
}

void TestSettingsDialog::sliders_eachPage_lineUpAlsoAfterTheFontChanges()
{
    // The values of a page are as wide as the widest of them, so that its
    // sliders end at the same place; the font changes it. Each page with
    // sliders lines up its own (M9.5-04).
    const QList<std::pair<QString, QList<const char*>>> pages{
        {QStringLiteral("&Thumbnail Mode"), {"thumbnailSize", "searchLevels"}},  // M32.5
        // The memory's on Advanced since M15, two more in M18.5, on their own
        // tab since M18.5-03; with the threads and the frames at once on the
        // Performance page since M32.
        {QStringLiteral("Performa&nce"),
         {"thumbnailMemory", "pageMemory", "archiveMemory", "decodeMemory", "preloadPages",
          "readThreads", "decodeThreads", "framesAtOnce", "maxMegapixels"}},
        {QStringLiteral("&Diagnostics"), {"maxLogFiles"}},  // Advanced's before M32.5
    };
    for (const auto& [tab, names] : pages) {
        SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"));
        ShowCategory(dialog, tab);
        OpenDetails(dialog);
        const auto ends = [&dialog, &names] {
            QSet<int> ends;
            for (const char* name : names) {
                const QSlider* slider =
                    Find<QSlider>(dialog, (QByteArray(name) + "Slider").constData());
                ends << slider->mapTo(&dialog, QPoint(slider->width(), 0)).x();
            }
            return ends;
        };
        QVERIFY2(ends().size() == 1, qPrintable(tab));

        const QLabel* value =
            Find<QLabel>(dialog, (QByteArray(names.first()) + "Value").constData());
        const int width = value->width();
        QFont larger = dialog.font();
        larger.setPointSize(larger.pointSize() * 2);
        dialog.setFont(larger);
        QTRY_VERIFY(value->width() > width);
        QVERIFY2(ends().size() == 1, qPrintable(tab));
        for (const char* name : names) {
            const QLabel* label = Find<QLabel>(dialog, (QByteArray(name) + "Value").constData());
            QVERIFY(label->width() >= label->fontMetrics().horizontalAdvance(label->text()));
        }
    }
}
void TestSettingsDialog::performanceAndThumbnailSliders_lineUpWithTheFontSizeOfTheTheme()
{
    // As the program opens the dialog: the size of the interface is in the
    // style sheet, which reaches the controls when they are shown, the
    // dialog first and its children after. The memory's on their own tab
    // since M18.5-03, on Advanced before; the search's levels with the
    // thumbnails' since M32.5 (Advanced's, with the logs', before).
    ApplyTheme(ThemePreference::Dark);
    ApplyFontSize(24);
    const auto restore = qScopeGuard([] { ApplyFontSize(0); });
    const QList<std::pair<QString, QList<const char*>>> pages{
        {QStringLiteral("Performa&nce"),
         {"thumbnailMemorySlider", "pageMemorySlider", "archiveMemorySlider", "decodeMemorySlider",
          "preloadPagesSlider", "readThreadsSlider", "decodeThreadsSlider", "framesAtOnceSlider",
          "maxMegapixelsSlider"}},
        {QStringLiteral("&Thumbnail Mode"), {"thumbnailSizeSlider", "searchLevelsSlider"}},
    };
    for (const auto& [tab, names] : pages) {
        SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"));
        ShowCategory(dialog, tab);
        OpenDetails(dialog);
        QSet<int> ends;
        for (const char* name : names) {
            const QSlider* slider = Find<QSlider>(dialog, name);
            QCOMPARE(slider->font().pointSize(), 24);
            ends << slider->mapTo(&dialog, QPoint(slider->width(), 0)).x();
        }
        QVERIFY2(ends.size() == 1, qPrintable(tab));
    }
}

void TestSettingsDialog::slider_aloneOnItsPage_keepsItsWidthWhileDragged()
{
    // A slider not lined up with others (the thumbnails' size since M15, the
    // reading history's since M30; the animation's frames until M32) keeps the room of its widest
    // value in the interface's font, which the style sheet gives its value after the slider:
    // dragged, it does not grow and shrink under the pointer.
    QVERIFY(QApplication::font().pointSize() < 16);
    ApplyFontSize(16);
    const auto restore = qScopeGuard([] { ApplyFontSize(0); });
    SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"), shortcuts_.get());
    for (const auto& [tab, name] :
         {std::pair{QStringLiteral("&Thumbnail Mode"), "thumbnailSizeSlider"},
          std::pair{QStringLiteral("&General"), "readingHistoryLimitSlider"}}) {
        ShowCategory(dialog, tab);
        auto* slider = Find<QSlider>(dialog, name);
        QCoreApplication::sendPostedEvents(nullptr, QEvent::LayoutRequest);
        const int width = slider->width();
        const int start = slider->value();
        slider->setSliderDown(true);
        for (int i = slider->minimum(); i <= slider->maximum(); ++i) {
            slider->setSliderPosition(i);
            QCoreApplication::sendPostedEvents(nullptr, QEvent::LayoutRequest);
            QVERIFY2(slider->width() == width, name);
        }
        slider->setSliderPosition(start);  // released where it was: nothing applied
        slider->setSliderDown(false);
    }
}

void TestSettingsDialog::mnemonics_eachCategoryInEachLanguage_eachLetterOnce()
{
    // Alt and a letter switch the categories (M15, 待確認問題 1): on a page,
    // a setting with a category's letter, or another setting's, would take
    // the key in turns with it. A check box's row has its label without
    // one: the check box has its own, and the label's would toggle it
    // (實作時的決定 2). In Chinese too, its texts with letters of their own:
    // the settings moved between the pages (docs/milestones/
    // M32.5-interface-structure.md, 實作時的決定 1). Each language built in
    // (M33).
    for (const QString& language : AvailableUiLanguages()) {
        QTranslator translator;
        if (language != QLatin1String("en")) {
            QVERIFY(translator.load(
                QStringLiteral(":/i18n/tsuzuku_%1.qm").arg(QString(language).replace(u'-', u'_'))));
            QCoreApplication::installTranslator(&translator);
        }
        const auto uninstall =
            qScopeGuard([&translator] { QCoreApplication::removeTranslator(&translator); });
        SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"), shortcuts_.get());
        CategoryList* categories = Categories(dialog);
        QVERIFY(categories != nullptr);
        QStringList problems;
        QHash<QChar, QString> category_letters;
        for (int i = 0; i < categories->CategoryCount(); ++i) {
            const QString name = categories->CategoryName(i);
            if (category_letters.contains(MnemonicOf(name))) {
                problems << QStringLiteral("%1, %2").arg(name, category_letters[MnemonicOf(name)]);
            }
            category_letters.insert(MnemonicOf(name), name);
        }
        for (int i = 0; i < categories->CategoryCount(); ++i) {
            QHash<QChar, QString> used = category_letters;
            for (const QWidget* widget : Pages(dialog)->widget(i)->findChildren<QWidget*>()) {
                QString text;
                if (const auto* label = qobject_cast<const QLabel*>(widget)) {
                    text = label->text();
                    if (MnemonicOf(text).isNull()) {
                        continue;
                    }
                    if (qobject_cast<const QCheckBox*>(label->buddy()) != nullptr) {
                        problems << QStringLiteral("a check box's row: %1").arg(text);
                    }
                } else if (const auto* button = qobject_cast<const QAbstractButton*>(widget)) {
                    text = button->text();
                }
                const QChar letter = MnemonicOf(text);
                if (letter.isNull()) {
                    continue;
                }
                if (used.contains(letter)) {
                    problems << QStringLiteral("%1: %2, %3")
                                    .arg(categories->CategoryName(i), text, used[letter]);
                }
                used.insert(letter, text);
            }
        }
        QVERIFY2(problems.isEmpty(),
                 qPrintable(language + QStringLiteral(":\n") + problems.join(u'\n')));
    }
}

void TestSettingsDialog::restoreAll_button_besideCloseWithoutALetter()
{
    // docs/milestones/M16.5-loading-and-reading-animation.md, 圖 3: below
    // the tabs, on the left, away from Close; without a letter (Alt and a
    // letter switch the tabs and the settings of each page, M15; this one
    // asks first anyway).
    SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"), shortcuts_.get());
    dialog.show();
    QVERIFY(QTest::qWaitForWindowExposed(&dialog));
    auto* restore_all = Find<QPushButton>(dialog, "restoreAllDefaults");
    QCOMPARE(restore_all->text(), QStringLiteral("Restore All Defaults"));
    auto* box = dialog.findChild<QDialogButtonBox*>();
    QVERIFY(box);
    QPushButton* close = box->button(QDialogButtonBox::Close);
    QVERIFY(close);
    QCOMPARE(restore_all->parentWidget(), close->parentWidget());
    QVERIFY(restore_all->geometry().right() < close->geometry().left());
    QVERIFY(!restore_all->isDefault() && !restore_all->autoDefault());
}

void TestSettingsDialog::look_sidebarAndCloseRow_apartFromThePage()
{
    // docs/milestones/M32.5-interface-structure.md, M32.5-02 (the owner's
    // R3): the categories on a sidebar of their own colour from the top to
    // the bottom, Restore All at its bottom, a line in the fields' border
    // colour at its edge; Close's row on a band of the bars' colour with a
    // line above it; the page on the dialog's colour between them. With the
    // list at the left and no tabs, the page was on the dialog's colour, the
    // dark theme's frames and lines hard to see on it.
    const auto restore = qScopeGuard([] { ApplyTheme(ThemePreference::Dark); });
    for (const ThemePreference theme : {ThemePreference::Dark, ThemePreference::Light}) {
        ApplyTheme(theme);
        const ThemeColors& colors = CurrentTheme();
        SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"), shortcuts_.get());
        dialog.show();
        QVERIFY(QTest::qWaitForWindowExposed(&dialog));
        const QImage image = dialog.grab().toImage();
        const auto at = [&image](int x, int y) {
            return image.pixelColor(x, y);
        };
        const int bottom = image.height() - 2;
        // The sidebar from the top to the bottom, under the list too.
        const QRect list = Categories(dialog)->geometry();
        QCOMPARE(at(1, 1), colors.sidebar);
        QCOMPARE(at(1, bottom), colors.sidebar);
        QCOMPARE(at(list.center().x(), list.bottom() - 2), colors.sidebar);
        // Its edge, beside the list: a line, then the page.
        const int y = list.bottom() - 2;
        int edge = 1;
        while (edge < image.width() - 1 && at(edge, y) == colors.sidebar) {
            ++edge;
        }
        QVERIFY(edge > list.right());
        QCOMPARE(at(edge, y), colors.input_border);
        QCOMPARE(at(edge + 1, y), colors.content);
        QCOMPARE(at(edge, 1), colors.input_border);
        QCOMPARE(at(edge, bottom), colors.input_border);
        // Restore All on the sidebar; Close on the band, which starts at the
        // sidebar's edge.
        auto* restore_all = Find<QPushButton>(dialog, "restoreAllDefaults");
        QVERIFY(restore_all->mapTo(&dialog, QPoint(restore_all->width() - 1, 0)).x() < edge);
        QPushButton* close = dialog.findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Close);
        QVERIFY(close != nullptr);
        const int right = image.width() - 2;
        QCOMPARE(at(right, bottom), colors.chrome);
        QCOMPARE(at(edge + 1, bottom), colors.chrome);
        int band = bottom;
        while (band > 0 && at(right, band) == colors.chrome) {
            --band;
        }
        QCOMPARE(at(right, band), colors.border);
        QCOMPARE(at(right, band - 1), colors.content);
        QVERIFY(band < close->mapTo(&dialog, QPoint(0, 0)).y());
    }
}

void TestSettingsDialog::look_linesAndListFrames_seenOnThePage()
{
    // docs/milestones/M32.5-interface-structure.md, M32.5-02 (the owner's
    // R3): the line after a group's title one colour, the menus' border
    // (before, sunken: its dark half hardly showed on the dark theme's page);
    // the lists framed in the fields' border colour, their headers as they
    // were (R3b: not a frame of their own); the categories' list without one.
    const auto restore = qScopeGuard([] { ApplyTheme(ThemePreference::Dark); });
    for (const ThemePreference theme : {ThemePreference::Dark, ThemePreference::Light}) {
        ApplyTheme(theme);
        const ThemeColors& colors = CurrentTheme();
        SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"), shortcuts_.get());
        dialog.show();
        QVERIFY(QTest::qWaitForWindowExposed(&dialog));
        // The groups' lines.
        auto* heading = dialog.findChild<QWidget*>(QStringLiteral("settingsSection"));
        QVERIFY(heading != nullptr);
        QFrame* line = nullptr;
        for (QFrame* frame : heading->findChildren<QFrame*>()) {
            if (frame->frameShape() == QFrame::HLine) {
                line = frame;
            }
        }
        QVERIFY(line != nullptr);
        const QImage drawn = line->grab().toImage();
        bool seen = false;
        for (int y = 0; y < drawn.height(); ++y) {
            seen = seen || drawn.pixelColor(drawn.width() / 2, y) == colors.menu_border;
        }
        QVERIFY2(seen, qPrintable(drawn.pixelColor(drawn.width() / 2, drawn.height() / 2).name()));
        // The lists: the external programs' and the shortcuts'.
        for (const auto& [category, name] :
             {std::pair{QStringLiteral("&Files and Archives"), "externalProgramsList"},
              std::pair{QStringLiteral("&Keyboard Shortcuts"), "shortcutTree"}}) {
            ShowCategory(dialog, category);
            auto* view = dialog.findChild<QTreeView*>(QLatin1String(name));
            QVERIFY2(view != nullptr, name);
            QTRY_VERIFY(view->isVisible());
            const QImage image = view->grab().toImage();
            QCOMPARE(image.pixelColor(0, image.height() / 2), colors.input_border);
            QCOMPARE(image.pixelColor(image.width() / 2, 0), colors.input_border);
            QCOMPARE(image.pixelColor(image.width() - 1, image.height() / 2), colors.input_border);
            // The header inside, not framed itself.
            QVERIFY(!view->isHeaderHidden());
            QVERIFY2(image.pixelColor(view->header()->width() / 2, 1) != colors.input_border, name);
        }
    }
}

void TestSettingsDialog::look_groupTitles_largerTheirSettingsALittleIn()
{
    // docs/milestones/M32.5-interface-structure.md, M32.5-02 (the owner's
    // R3): a group's title a quarter larger than its settings, bold; the
    // settings two thirds of a line in from it, their labels' texts and what
    // spans the row (the presets' row, the estimated use) alike, the fields
    // with them.
    SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"), shortcuts_.get());
    dialog.show();
    QVERIFY(QTest::qWaitForWindowExposed(&dialog));
    const QFont settings_font = dialog.font();
    for (QLabel* title : dialog.findChildren<QLabel*>(QStringLiteral("settingsSectionTitle"))) {
        QVERIFY(title->font().bold());
        QCOMPARE(title->font().pointSizeF(), settings_font.pointSizeF() * 1.25);
    }
    const int indent = QFontMetrics(settings_font).height() * 2 / 3;
    QVERIFY(indent > 0);
    // Where a widget's text starts, in the page.
    const auto text_left = [](QWidget* widget, QWidget* page) {
        return widget->mapTo(page, widget->contentsRect().topLeft()).x();
    };
    ShowCategory(dialog, QStringLiteral("&General"));
    QWidget* page = Pages(dialog)->currentWidget();
    auto* title = page->findChild<QLabel*>(QStringLiteral("settingsSectionTitle"));
    QVERIFY(title != nullptr);
    const int title_left = text_left(title, page);
    int labels = 0;
    for (QLabel* label : page->findChildren<QLabel*>()) {
        if (label->buddy() == nullptr || !label->isVisible() ||
            label->objectName() == QLatin1String("settingsSectionTitle")) {
            continue;
        }
        const QFormLayout* form = FormOf(label);
        if (form == nullptr || FormRow(form, label) < 0 ||
            form->itemAt(FormRow(form, label), QFormLayout::LabelRole) == nullptr ||
            form->itemAt(FormRow(form, label), QFormLayout::LabelRole)->widget() != label) {
            continue;  // not a row's label
        }
        QCOMPARE(text_left(label, page) - title_left, indent);
        ++labels;
    }
    QVERIFY(labels > 3);
    // The performance page's rows that span the form.
    ShowCategory(dialog, QStringLiteral("Performa&nce"));
    page = Pages(dialog)->currentWidget();
    title = nullptr;  // a group's, not the details' (its arrow before it)
    for (QLabel* each : page->findChildren<QLabel*>(QStringLiteral("settingsSectionTitle"))) {
        if (each->buddy() == nullptr) {
            title = each;
        }
    }
    QVERIFY(title != nullptr);
    auto* preset_row = page->findChild<QWidget*>(QStringLiteral("performancePresetRow"));
    QVERIFY(preset_row != nullptr);
    auto* preset_label = preset_row->findChild<QLabel*>();
    QVERIFY(preset_label != nullptr);
    QCOMPARE(text_left(preset_label, page) - text_left(title, page), indent);
    auto* usage = page->findChild<MemoryUsageView*>();
    QVERIFY(usage != nullptr);
    QCOMPARE(text_left(usage, page) - text_left(title, page), indent);
}

void TestSettingsDialog::form_rowWiderThanThePage_itsFieldUnderTheLabelFromItsText()
{
    // docs/milestones/M32.5-interface-structure.md, M32.5-03: at the largest
    // fonts the dialog as wide as the screen and no wider (M18.5-07; with the
    // list at the left, 32 points in English were 2262 pixels): a field that
    // does not fit beside its label goes under it, from where the labels'
    // texts start, the titles out at the left; the rows that fit stay.
    SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"), shortcuts_.get());
    dialog.show();
    QVERIFY(QTest::qWaitForWindowExposed(&dialog));
    ShowCategory(dialog, QStringLiteral("&Viewing"));
    QWidget* page = Pages(dialog)->currentWidget();
    auto* form = page->findChild<QFormLayout*>();
    QVERIFY(form != nullptr);
    QCOMPARE(form->rowWrapPolicy(), QFormLayout::WrapLongRows);
    const auto wrapped = [form] {
        QList<int> rows;
        for (int row = 0; row < form->rowCount(); ++row) {
            const QLayoutItem* label = form->itemAt(row, QFormLayout::LabelRole);
            const QLayoutItem* field = form->itemAt(row, QFormLayout::FieldRole);
            if (label != nullptr && field != nullptr && label->widget() != nullptr &&
                label->widget()->isVisible() &&
                field->geometry().top() > label->geometry().bottom()) {
                rows << row;
            }
        }
        return rows;
    };
    // As wide as it would be (on a screen not narrower, offscreen's is 800
    // pixels): none wraps. As narrow as it can be: some do.
    dialog.resize(dialog.sizeHint().width(), dialog.height());
    QTRY_VERIFY(wrapped().isEmpty());
    dialog.resize(dialog.minimumSizeHint().width(), dialog.height());
    QTRY_VERIFY(!wrapped().isEmpty());
    // A field too wide for its column under its label, from where the
    // labels' texts start; one whose label is too wide for theirs in its
    // column, on the next line. None from the titles.
    const QWidget* heading = page->findChild<QWidget*>(QStringLiteral("settingsSection"));
    QVERIFY(heading != nullptr);
    int from_the_labels = 0;
    for (const int row : wrapped()) {
        const QRect label = form->itemAt(row, QFormLayout::LabelRole)->geometry();
        const QRect field = form->itemAt(row, QFormLayout::FieldRole)->geometry();
        QVERIFY2(field.left() >= label.left(), qPrintable(QString::number(row)));
        QVERIFY(heading->geometry().left() < label.left());
        from_the_labels += field.left() == label.left() ? 1 : 0;
    }
    QVERIFY(from_the_labels > 0);
}

void TestSettingsDialog::restoreAll_confirmed_everyTabAndTheShortcutsAtTheirDefaults()
{
    // As each tab's Restore Defaults and the shortcuts' Reset All, at once,
    // once asked.
    settings_->SetTheme(ThemePreference::Light);                  // General
    settings_->SetFontSize(20);                                   // General
    settings_->SetThumbnailSize(300);                             // Thumbnails
    settings_->SetPreviewDisplayMode(DisplayMode::OriginalSize);  // Preview
    settings_->SetPreviewAnimationSpeed(2.0);                     // Animation
    settings_->SetReadingWidthPercent(70);                        // Reading
    settings_->SetConfirmMoveToTrash(false);                      // File Operations
    settings_->SetPreviewWheelZooms(true);                        // Mouse
    settings_->SetPreloadPages(7);                                // Memory
    settings_->SetLogLevel(LogLevel::Debug);                      // Advanced
    QVERIFY(shortcuts_->SetShortcuts(KeyContext::ThumbnailMode, KeyAction::SelectAll,
                                     {QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_A)}));
    SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"), shortcuts_.get());
    int asked = 0;
    dialog.SetRestoreAllQuestion([&asked] {
        ++asked;
        return true;
    });
    QSignalSpy changed(&dialog, &SettingsDialog::SettingsChanged);
    Find<QPushButton>(dialog, "restoreAllDefaults")->click();
    QCOMPARE(asked, 1);
    const Settings defaults{QString()};  // never loaded: every value is the default
    QCOMPARE(settings_->GetTheme(), defaults.GetTheme());
    QCOMPARE(settings_->GetFontSize(), defaults.GetFontSize());
    QCOMPARE(settings_->GetThumbnailSize(), defaults.GetThumbnailSize());
    QCOMPARE(settings_->GetPreviewDisplayMode(), defaults.GetPreviewDisplayMode());
    QCOMPARE(settings_->GetPreviewAnimationSpeed(), defaults.GetPreviewAnimationSpeed());
    QCOMPARE(settings_->GetReadingWidthPercent(), defaults.GetReadingWidthPercent());
    QCOMPARE(settings_->GetConfirmMoveToTrash(), defaults.GetConfirmMoveToTrash());
    QCOMPARE(settings_->GetPreviewWheelZooms(), defaults.GetPreviewWheelZooms());
    QCOMPARE(settings_->GetPreloadPages(), defaults.GetPreloadPages());
    QCOMPARE(settings_->GetLogLevel(), defaults.GetLogLevel());
    QCOMPARE(shortcuts_->GetShortcut(KeyContext::ThumbnailMode, KeyAction::SelectAll),
             QKeySequence(Qt::CTRL | Qt::Key_A));
    QVERIFY(changed.count() > 0);
}

void TestSettingsDialog::restoreAll_cancelled_nothingChanges()
{
    settings_->SetTheme(ThemePreference::Light);
    settings_->SetPreloadPages(7);
    QVERIFY(shortcuts_->SetShortcuts(KeyContext::ThumbnailMode, KeyAction::SelectAll,
                                     {QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_A)}));
    SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"), shortcuts_.get());
    dialog.SetRestoreAllQuestion([] { return false; });
    QSignalSpy changed(&dialog, &SettingsDialog::SettingsChanged);
    Find<QPushButton>(dialog, "restoreAllDefaults")->click();
    QCOMPARE(settings_->GetTheme(), ThemePreference::Light);
    QCOMPARE(settings_->GetPreloadPages(), 7);
    QCOMPARE(shortcuts_->GetShortcut(KeyContext::ThumbnailMode, KeyAction::SelectAll),
             QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_A));
    QCOMPARE(changed.count(), 0);
}

void TestSettingsDialog::labels_withAMnemonic_giveTheirControlTheFocus()
{
    // Alt and a label's letter give its control the focus. The sliders with
    // their values (a widget around them) took none: the focus stayed where
    // it was.
#ifdef Q_OS_APPLE
    // Qt gives no letters on Apple's platforms, as their programs have none
    // (qkeysequence.cpp, qt_sequence_no_mnemonics): a label's letter does
    // nothing there (M19, CI; the roadmap's M19-R3).
    QVERIFY(QKeySequence::mnemonic(QStringLiteral("&Language:")).isEmpty());
#else
    SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"), shortcuts_.get());
    ShowCategory(dialog, QStringLiteral("&General"));
    dialog.activateWindow();
    QVERIFY(QTest::qWaitForWindowActive(&dialog));
    CategoryList* tabs = Categories(dialog);
    QStringList problems;
    int labels = 0;
    for (int i = 0; i < tabs->CategoryCount(); ++i) {
        tabs->SetCurrentCategory(i);
        for (const QLabel* label : Pages(dialog)->widget(i)->findChildren<QLabel*>()) {
            const QChar letter = MnemonicOf(label->text());
            QWidget* control = label->buddy();
            if (letter.isNull() || control == nullptr || !control->isVisible() ||
                !control->isEnabled()) {
                continue;
            }
            while (control->focusProxy() != nullptr) {
                control = control->focusProxy();
            }
            tabs->setFocus();  // elsewhere first
            QTest::keyClick(&dialog, Qt::Key(letter.unicode()), Qt::AltModifier);
            if (QApplication::focusWidget() != control) {
                problems << label->text();
            }
            ++labels;
        }
    }
    QVERIFY(labels >= 30);
    QVERIFY2(problems.isEmpty(), qPrintable(problems.join(u'\n')));
#endif
}

void TestSettingsDialog::labels_withAMnemonic_haveABuddy()
{
    // Alt and the underlined letter go to the control. A label without one
    // (QFormLayout gives none to a row of several controls) shows the "&".
    SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"), shortcuts_.get());
    for (const QLabel* label : dialog.findChildren<QLabel*>()) {
        if (label->text().contains(QLatin1Char('&'))) {
            QVERIFY2(label->buddy() != nullptr, qPrintable(label->text()));
        }
    }
}

void TestSettingsDialog::enterKey_inTheProgramsList_pressesNoButton()
{
    // In a dialog Enter presses the default button, which would be "Add…"
    // here (the first button; the program's field before M30): there is none.
    settings_->SetExternalPrograms({{QStringLiteral("Viewer"), QStringLiteral("C:/viewer.exe")}});
    SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"), shortcuts_.get());
    CategoryList* tabs = Categories(dialog);
    for (int i = 0; i < tabs->CategoryCount(); ++i) {
        if (tabs->CategoryName(i) == QLatin1String("&Files and Archives")) {
            tabs->SetCurrentCategory(i);
        }
    }
    dialog.show();
    QVERIFY(QTest::qWaitForWindowExposed(&dialog));
    QPushButton* add = Find<QPushButton>(dialog, "addProgramButton");
    dialog.SetProgramChooser([](const QString&) { return std::optional<QString>(); });
    QSignalSpy added(add, &QPushButton::clicked);
    QTreeWidget* programs = Find<QTreeWidget>(dialog, "externalProgramsList");
    programs->setFocus();
    QTest::keyClick(programs, Qt::Key_Return);
    QCOMPARE(added.count(), 0);
    QVERIFY(dialog.isVisible());
    QCOMPARE(settings_->GetExternalPrograms().size(), 1);
    for (const QPushButton* button : dialog.findChildren<QPushButton*>()) {
        QVERIFY2(!button->isDefault() && !button->autoDefault(), qPrintable(button->text()));
    }
}

void TestSettingsDialog::restoreDefaults_eachTab_resetsOnlyItsSettings()
{
    // Nothing at its default.
    settings_->SetLanguage(QStringLiteral("en"));
    settings_->SetTheme(ThemePreference::Light);
    settings_->SetFontSize(20);
    settings_->SetThumbnailSize(210);  // between the steps, next to the default
    settings_->SetShowFilenames(false);
    settings_->SetFilenameFontSize(14);
    settings_->SetPreviewDisplayMode(DisplayMode::OriginalSize);
    settings_->SetPreviewCustomScale(250);
    settings_->SetPreviewInterpolation(Interpolation::Lanczos);
    settings_->SetPreviewAnimationAutoplay(false);
    settings_->SetPreviewAnimationLoop(false);
    settings_->SetPreviewAnimationSpeed(2.0);
    settings_->SetPreviewAnimationFramesAtOnce(6);
    settings_->SetPreviewAnimationStopWhenTooSlow(false);
    settings_->SetPreviewAnimationDoublePage(DoublePageAnimation::InOrder);
    settings_->SetDoublePage(true);
    settings_->SetDoublePageFirstPageSingle(false);
    settings_->SetDoublePageWidePageSingle(false);
    settings_->SetAtLastPage(AtLastPage::Stay);
    settings_->SetReadingDirection(ReadingDirection::LeftToRight);
    settings_->SetArrowKeyTurn(ArrowKeyTurn::ByReadingDirection);  // M26.5
    settings_->SetShrinkOnly(true);                                // M27
    settings_->SetAutoRotation(AutoRotation::Counterclockwise);
    settings_->SetDoublePageWidePageRatio(1.75);
    settings_->SetPreviousFolderPage(PreviousFolderPage::LastPage);  // M27-01
    settings_->SetPageBackground(
        PageBackground{.kind = PageBackground::Kind::Custom, .custom = QColor(0x33, 0x66, 0x99)});
    settings_->SetPreviewWheelZooms(true);
    settings_->SetPreviewClickToTurn(false);
    for (const MouseList& list : MouseLists()) {
        settings_->SetMouseAction(list.mode, list.input, KeyAction::GoUp);  // no input's default
    }
    settings_->SetSliderThumbnails(false);
    for (const LayoutBar bar : {LayoutBar::Top, LayoutBar::Bottom}) {
        settings_->SetBarMode(bar, BarMode::AutoHide);  // M28
    }
    settings_->SetBarMode(LayoutBar::Left, BarMode::Shown);  // M28.5, auto-hidden by default
    settings_->SetConfirmMoveToTrash(false);
    settings_->SetExternalPrograms(
        {{QStringLiteral("Viewer"), QStringLiteral("C:/Tools/viewer.exe")}});
    settings_->SetReadThreadCount(4);
    settings_->SetThreadCount(8);
    settings_->SetThumbnailMemoryLimitMb(1024);
    settings_->SetPageMemoryLimitMb(1024);
    settings_->SetArchiveMemoryLimitMb(1024);  // M18.5
    settings_->SetDecodeMemoryLimitMb(512);
    settings_->SetPreloadPages(7);
    settings_->SetShowDebugOverlay(true);
    settings_->SetUseTrash(false);
    settings_->SetMaxImageMegapixels(500);
    settings_->SetLogLevel(LogLevel::Debug);
    settings_->SetMaxLogFiles(50);
    settings_->SetReadingWidthPercent(70);
    settings_->SetReadingOriginalSize(true);
    settings_->SetReadingMaxWidth(1600);
    settings_->SetReadingPageGap(8);
    settings_->SetReadingSmoothScrolling(false);
    settings_->SetOpenImageMode(ViewMode::Reading);
    settings_->SetOpenFolderMode(ViewMode::Thumbnail);
    settings_->SetReadingHistoryLimit(50);  // M30
    settings_->SetStartupOpen(StartupOpen::Welcome);
    settings_->SetDetectFilenameEncoding(false);
    // Not the default, which is the system's (M33).
    settings_->SetFallbackFilenameEncoding(Settings(QString()).GetFallbackFilenameEncoding() ==
                                                   FilenameDecoder::Encoding::Big5
                                               ? FilenameDecoder::Encoding::Gbk
                                               : FilenameDecoder::Encoding::Big5);
    settings_->SetShowHiddenItems(true);  // M29
    settings_->SetSearchLevels(20);       // M29
    QVERIFY(shortcuts_->SetShortcuts(KeyContext::ThumbnailMode, KeyAction::SelectAll,
                                     {QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_A)}));
    SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"), shortcuts_.get());
    QSignalSpy changed(&dialog, &SettingsDialog::SettingsChanged);
    const Settings defaults{QString()};  // never loaded: every value is the default

    Find<QPushButton>(dialog, "appearanceDefaults")->click();
    QCOMPARE(settings_->GetLanguage(), QStringLiteral("en"));  // kept (R2-U138, M31.5)
    QCOMPARE(settings_->GetTheme(), defaults.GetTheme());
    QCOMPARE(settings_->GetFontSize(), defaults.GetFontSize());
    QCOMPARE(Find<QComboBox>(dialog, "fontSizeCombo")->currentText(),
             QStringLiteral("Same as the System"));
    QCOMPARE(settings_->GetOpenImageMode(), defaults.GetOpenImageMode());              // M14-08
    QCOMPARE(settings_->GetOpenFolderMode(), defaults.GetOpenFolderMode());            // M14-07
    QCOMPARE(settings_->GetReadingHistoryLimit(), defaults.GetReadingHistoryLimit());  // M30
    QCOMPARE(settings_->GetStartupOpen(), defaults.GetStartupOpen());
    // What both page modes share (General's since M15) and the hidden items
    // on other pages since M32.5 (docs/milestones/M32.5-interface-structure.md,
    // 實作時的決定 1).
    QCOMPARE(settings_->GetPreviewInterpolation(), Interpolation::Lanczos);
    QCOMPARE(settings_->GetBarMode(LayoutBar::Left), BarMode::Shown);
    QVERIFY(settings_->GetShowHiddenItems());
    QCOMPARE(settings_->GetThumbnailSize(), 210);  // the other pages keep theirs

    Find<QPushButton>(dialog, "thumbnailsDefaults")->click();
    QCOMPARE(settings_->GetThumbnailSize(), defaults.GetThumbnailSize());
    QCOMPARE(Find<QLabel>(dialog, "thumbnailSizeValue")->text(), QStringLiteral("200 pixels"));
    QCOMPARE(settings_->GetShowFilenames(), defaults.GetShowFilenames());
    QCOMPARE(settings_->GetFilenameFontSize(), defaults.GetFilenameFontSize());
    // The hidden items (General's before) and the search (Advanced's) with
    // the thumbnail mode's since M32.5.
    QCOMPARE(settings_->GetShowHiddenItems(), defaults.GetShowHiddenItems());
    QCOMPARE(settings_->GetSearchLevels(), defaults.GetSearchLevels());
    QCOMPARE(settings_->GetThumbnailMemoryLimitMb(), 1024);  // on Memory since M18.5-03
    QCOMPARE(settings_->GetPreviewDisplayMode(), DisplayMode::OriginalSize);

    QCOMPARE(settings_->GetPreviewAnimationSpeed(), 2.0);
    QCOMPARE(settings_->GetArrowKeyTurn(), ArrowKeyTurn::ByReadingDirection);
    Find<QPushButton>(dialog, "previewDefaults")->click();
    QCOMPARE(settings_->GetPreviewDisplayMode(), defaults.GetPreviewDisplayMode());
    QCOMPARE(settings_->GetPreviewCustomScale(), defaults.GetPreviewCustomScale());
    QCOMPARE(settings_->GetReadingDirection(), defaults.GetReadingDirection());
    QCOMPARE(settings_->GetArrowKeyTurn(), defaults.GetArrowKeyTurn());
    QCOMPARE(settings_->GetAutoRotation(), defaults.GetAutoRotation());  // M27
    // The wheel and the click on the mouse's tab since M26.
    QVERIFY(settings_->GetPreviewWheelZooms());
    QCOMPARE(settings_->GetPreviewClickLayout(), ClickLayout::None);
    QCOMPARE(settings_->GetPageMemoryLimitMb(), 1024);  // on Memory since M18.5-03
    QCOMPARE(settings_->GetPreloadPages(), 7);
    QCOMPARE(settings_->GetDoublePage(), defaults.GetDoublePage());
    QCOMPARE(settings_->GetDoublePageFirstPageSingle(), defaults.GetDoublePageFirstPageSingle());
    QCOMPARE(settings_->GetDoublePageWidePageSingle(), defaults.GetDoublePageWidePageSingle());
    QCOMPARE(settings_->GetDoublePageWidePageRatio(), defaults.GetDoublePageWidePageRatio());
    QCOMPARE(settings_->GetPreviewAnimationDoublePage(), DoublePageAnimation::InOrder);
    QVERIFY(!settings_->GetPreviewAnimationAutoplay());  // on the animations' tab (M12-06)
    QCOMPARE(settings_->GetPreviewAnimationSpeed(), 2.0);
    QCOMPARE(settings_->GetBarMode(LayoutBar::Top), BarMode::AutoHide);

    // What both page modes share (General's since M15) and the animations'
    // (their own page's since M12-06), on the viewing page since M32.5.
    Find<QPushButton>(dialog, "viewingDefaults")->click();
    QCOMPARE(settings_->GetPreviewInterpolation(), defaults.GetPreviewInterpolation());
    QCOMPARE(settings_->GetShrinkOnly(), defaults.GetShrinkOnly());  // M27
    QCOMPARE(settings_->GetPageBackground(), defaults.GetPageBackground());
    QCOMPARE(Find<QComboBox>(dialog, "backgroundCombo")->currentData().toInt(),
             static_cast<int>(PageBackground::Kind::Theme));
    QCOMPARE(SwatchColour(*Find<QPushButton>(dialog, "backgroundSwatch")),
             CurrentTheme().content.name());
    QCOMPARE(settings_->GetAtLastPage(), defaults.GetAtLastPage());
    QCOMPARE(settings_->GetPreviousFolderPage(), defaults.GetPreviousFolderPage());  // M27-01
    QCOMPARE(settings_->GetSliderThumbnails(), defaults.GetSliderThumbnails());
    for (const LayoutBar bar : {LayoutBar::Top, LayoutBar::Bottom, LayoutBar::Left}) {
        QCOMPARE(settings_->GetBarMode(bar), defaults.GetBarMode(bar));
    }
    QCOMPARE(settings_->GetPreviewAnimationAutoplay(), defaults.GetPreviewAnimationAutoplay());
    QCOMPARE(settings_->GetPreviewAnimationLoop(), defaults.GetPreviewAnimationLoop());
    QCOMPARE(settings_->GetPreviewAnimationSpeed(), defaults.GetPreviewAnimationSpeed());
    QCOMPARE(settings_->GetPreviewAnimationFramesAtOnce(), 6);  // the Performance page's (M32)
    QCOMPARE(settings_->GetPreviewAnimationStopWhenTooSlow(),
             defaults.GetPreviewAnimationStopWhenTooSlow());
    QCOMPARE(settings_->GetPreviewAnimationDoublePage(), defaults.GetPreviewAnimationDoublePage());
    QVERIFY(Find<QComboBox>(dialog, "animationTooSlowCombo")->isEnabled());
    QCOMPARE(settings_->GetReadingWidthPercent(), 70);
    // Set again: the reading mode's page keeps it (M28: its control bars
    // before).
    settings_->SetBarMode(LayoutBar::Top, BarMode::AutoHide);

    Find<QPushButton>(dialog, "readingDefaults")->click();  // M14
    QCOMPARE(settings_->GetReadingWidthPercent(), defaults.GetReadingWidthPercent());
    QCOMPARE(settings_->GetReadingOriginalSize(), defaults.GetReadingOriginalSize());
    QCOMPARE(settings_->GetReadingMaxWidth(), defaults.GetReadingMaxWidth());
    QCOMPARE(settings_->GetReadingPageGap(), defaults.GetReadingPageGap());
    QCOMPARE(settings_->GetReadingSmoothScrolling(), defaults.GetReadingSmoothScrolling());
    QCOMPARE(settings_->GetBarMode(LayoutBar::Top), BarMode::AutoHide);
    QVERIFY(!settings_->GetConfirmMoveToTrash());
    QVERIFY(!settings_->GetUseTrash());

    Find<QPushButton>(dialog, "fileOperationsDefaults")->click();
    QCOMPARE(settings_->GetUseTrash(), defaults.GetUseTrash());
    QVERIFY(Find<QCheckBox>(dialog, "confirmTrashCheck")->isEnabled());
    QCOMPARE(settings_->GetConfirmMoveToTrash(), defaults.GetConfirmMoveToTrash());
    QCOMPARE(settings_->GetExternalPrograms(), defaults.GetExternalPrograms());
    QCOMPARE(Find<QTreeWidget>(dialog, "externalProgramsList")->topLevelItemCount(), 0);
    // The names in archives (M15: left out since M9), Advanced's before,
    // with the files' since M32.5.
    QCOMPARE(settings_->GetDetectFilenameEncoding(), defaults.GetDetectFilenameEncoding());
    QCOMPARE(settings_->GetFallbackFilenameEncoding(), defaults.GetFallbackFilenameEncoding());
    QCOMPARE(settings_->GetReadThreadCount(), 4);
    QCOMPARE(settings_->GetPreloadPages(), 7);

    // The mouse's own tab (M26), the preview mode's wheel and click with it.
    Find<QPushButton>(dialog, "mouseDefaults")->click();
    QCOMPARE(settings_->GetPreviewClickLayout(), defaults.GetPreviewClickLayout());
    QCOMPARE(settings_->GetPreviewClickToTurn(), defaults.GetPreviewClickToTurn());
    QCOMPARE(settings_->GetPreviewWheelZooms(), defaults.GetPreviewWheelZooms());
    for (const MouseList& list : MouseLists()) {
        QCOMPARE(MouseActionData(*settings_, list.mode, list.input),
                 MouseActionData(defaults, list.mode, list.input));
    }
    QVERIFY(!Find<QComboBox>(dialog, "previewDoubleClickCombo")->isEnabled());  // clicks turn
    QCOMPARE(settings_->GetPreloadPages(), 7);

    // The memory's own tab since M18.5-03 (Advanced's before), the pixel
    // limit with it (M18.5); the Performance page since M32, with the
    // threads (Advanced's before) and the frames at once (Animation's).
    Find<QPushButton>(dialog, "performanceDefaults")->click();
    QCOMPARE(settings_->GetThumbnailMemoryLimitMb(), defaults.GetThumbnailMemoryLimitMb());
    QCOMPARE(settings_->GetPageMemoryLimitMb(), defaults.GetPageMemoryLimitMb());
    QCOMPARE(settings_->GetArchiveMemoryLimitMb(), defaults.GetArchiveMemoryLimitMb());
    QCOMPARE(settings_->GetDecodeMemoryLimitMb(), defaults.GetDecodeMemoryLimitMb());
    QCOMPARE(settings_->GetMaxImageMegapixels(), defaults.GetMaxImageMegapixels());
    QCOMPARE(settings_->GetPreloadPages(), defaults.GetPreloadPages());
    QCOMPARE(settings_->GetReadThreadCount(), defaults.GetReadThreadCount());
    QCOMPARE(settings_->GetThreadCount(), defaults.GetThreadCount());
    QCOMPARE(settings_->GetPreviewAnimationFramesAtOnce(),
             defaults.GetPreviewAnimationFramesAtOnce());
    QCOMPARE(settings_->GetLogLevel(), LogLevel::Debug);  // the diagnostics'

    // Advanced's (M15) since M32.5 on a page of their own.
    Find<QPushButton>(dialog, "diagnosticsDefaults")->click();
    QCOMPARE(settings_->GetShowDebugOverlay(), defaults.GetShowDebugOverlay());
    QCOMPARE(settings_->GetLogLevel(), defaults.GetLogLevel());
    QCOMPARE(settings_->GetMaxLogFiles(), defaults.GetMaxLogFiles());

    // The shortcuts have "Reset All" on their own tab.
    QCOMPARE(shortcuts_->GetShortcut(KeyContext::ThumbnailMode, KeyAction::SelectAll),
             QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_A));
    QVERIFY(changed.count() >= 28);
    // At the defaults already: nothing changes.
    changed.clear();
    for (const char* name : {"appearanceDefaults", "thumbnailsDefaults", "previewDefaults",
                             "viewingDefaults", "readingDefaults", "fileOperationsDefaults",
                             "mouseDefaults", "performanceDefaults", "diagnosticsDefaults"}) {
        Find<QPushButton>(dialog, name)->click();
    }
    QCOMPARE(changed.count(), 0);
}

void TestSettingsDialog::useTrash_off_disablesTheConfirmation()
{
    SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"));
    QCheckBox* confirm = Find<QCheckBox>(dialog, "confirmTrashCheck");
    QVERIFY(confirm->isEnabled());
    QComboBox* method = Find<QComboBox>(dialog, "deleteMethodCombo");
    Choose(method, false);
    QVERIFY(!confirm->isEnabled());  // deleting for good always asks
    Choose(method, true);
    QVERIFY(confirm->isEnabled());
}

void TestSettingsDialog::deleteMethod_isALabelledRowAboveTheConfirmation()
{
    // A choice with a label as the other settings, not a box that is easy to
    // miss (M6-04); on the file operations' tab since M9.5, first, above the
    // confirmation it turns off.
    SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"));
    ShowCategory(dialog, QStringLiteral("&Files and Archives"));
    QComboBox* method = Find<QComboBox>(dialog, "deleteMethodCombo");
    QVERIFY(method->isVisible());
    QCOMPARE(method->count(), 2);
    QCOMPARE(method->currentData(), QVariant(true));  // to the trash, the default
    const QList<QLabel*> labels = dialog.findChildren<QLabel*>();
    QVERIFY(std::any_of(labels.cbegin(), labels.cend(),
                        [method](const QLabel* label) { return label->buddy() == method; }));
    const auto top = [&dialog](const QWidget* widget) {
        return widget->mapTo(&dialog, QPoint()).y();
    };
    QVERIFY(top(method) < top(Find<QCheckBox>(dialog, "confirmTrashCheck")));
    QVERIFY(top(method) < top(Find<QTreeWidget>(dialog, "externalProgramsList")));
    QVERIFY(Find<QCheckBox>(dialog, "useTrashCheck") == nullptr);
}
void TestSettingsDialog::language_other_showsTheRestartNote()
{
    SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"));
    const QLabel* note = Find<QLabel>(dialog, "languageNote");
    QVERIFY(note->isHidden());
    Choose(Find<QComboBox>(dialog, "languageCombo"), QStringLiteral("en"));
    QVERIFY(!note->isHidden());
    Choose(Find<QComboBox>(dialog, "languageCombo"), QStringLiteral("zh-TW"));
    QVERIFY(note->isHidden());
    // The system's is the one running: nothing to restart for (M33).
    Choose(Find<QComboBox>(dialog, "languageCombo"), QStringLiteral("system"));
    QVERIFY(note->isHidden());
    QCOMPARE(settings_->GetLanguage(), QStringLiteral("system"));
}

void TestSettingsDialog::language_items_theSystemsFirstThenEachInItsOwnWords()
{
    // docs/milestones/M33-interface-languages.md, 設計重點 1: the system's
    // (a new settings file's), saying which language it is; then each
    // language with a translation, in its own words.
    const auto items = [](const QComboBox* combo) {
        QList<std::pair<QString, QString>> found;
        for (int i = 0; i < combo->count(); ++i) {
            found.append({combo->itemText(i), combo->itemData(i).toString()});
        }
        return found;
    };
    {
        SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"));
        const auto* combo = Find<QComboBox>(dialog, "languageCombo");
        QCOMPARE(items(combo),
                 (QList<std::pair<QString, QString>>{
                     {QStringLiteral("Same as the System (繁體中文)"), QStringLiteral("system")},
                     {QStringLiteral("English"), QStringLiteral("en")},
                     {QStringLiteral("繁體中文"), QStringLiteral("zh-TW")},
                     {QStringLiteral("简体中文"), QStringLiteral("zh-CN")}}));
        QCOMPARE(combo->currentData().toString(), QStringLiteral("system"));
    }
    SetSystemLanguagesForTesting(QStringList{QStringLiteral("en-US")});
    SettingsDialog dialog(*settings_, QStringLiteral("en"));
    QCOMPARE(Find<QComboBox>(dialog, "languageCombo")->itemText(0),
             QStringLiteral("Same as the System (English)"));
}

void TestSettingsDialog::fontSize_note_saysItAppliesWhenClosed()
{
    SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"));
    const QLabel* note = Find<QLabel>(dialog, "fontSizeNote");
    QVERIFY(note != nullptr);
    QVERIFY(note->text().contains(QLatin1String("closed")));
    QVERIFY(!note->isHidden());
}

void TestSettingsDialog::filenameFontSize_changes_areWrittenAtOnce()
{
    settings_->SetFilenameFontSize(14);
    SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"));
    QSignalSpy changed(&dialog, &SettingsDialog::SettingsChanged);
    auto* combo = Find<QComboBox>(dialog, "filenameFontSizeCombo");
    QVERIFY(combo != nullptr);
    QCOMPARE(combo->currentText(), QStringLiteral("14 pt"));
    TypeInto(combo, QStringLiteral("20"));
    QCOMPARE(settings_->GetFilenameFontSize(), 20);
    // The first of the list: the size of the interface (M16; the lowest
    // value of a spin box before).
    Choose(combo, 0);
    QCOMPARE(settings_->GetFilenameFontSize(), 0);
    QCOMPARE(combo->currentText(), QStringLiteral("Same as the Interface"));
    QCOMPARE(changed.count(), 2);
}

void TestSettingsDialog::fontSize_firstItem_isTheSystemSize()
{
    // The first of the list (M16; the lowest value of a spin box before).
    settings_->SetFontSize(12);
    SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"));
    auto* combo = Find<QComboBox>(dialog, "fontSizeCombo");
    Choose(combo, 0);
    QCOMPARE(settings_->GetFontSize(), 0);
    QCOMPARE(combo->currentText(), QStringLiteral("Same as the System"));
    Choose(combo, 9);
    QCOMPARE(settings_->GetFontSize(), 9);
}

void TestSettingsDialog::numberBoxes_numberTyped_appliedOnEnter()
{
    // M16 (the owner): a number typed over the special text applies with
    // Enter. The spin box before took no digit after "System".
    for (const NumberBox& box : NumberBoxes()) {
        SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"));
        auto* combo = Find<QComboBox>(dialog, box.name);
        QVERIFY2(combo != nullptr && combo->isEditable(), box.name);
        QCOMPARE(combo->currentText(), box.special);  // the default
        TypeInto(combo, QString::number(box.typed));
        QCOMPARE((settings_.get()->*box.get)(), box.typed);
        QCOMPARE(combo->currentText(), box.typed_text);
    }
}

void TestSettingsDialog::typedFields_thenEscape_droppedAndLeftWithTheDialogOpen()
{
    // M23-02 (the owner, in the acceptance): typed in a field, neither
    // entered nor left, then Esc: what was typed is dropped and the field
    // left, the dialog stays open (M23-01 closed it); Esc again closes it.
    // In a field with nothing typed, Esc closes it at once, as before.
    settings_->SetPreviewDisplayMode(DisplayMode::CustomScale);  // its scale enabled
    for (const TypedField& field : TypedFields()) {
        SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"));
        auto* box = Find<QWidget>(dialog, field.name);
        QVERIFY2(box != nullptr, field.name);
        const QVariant setting = field.get(*settings_);
        const QString shown = TextOf(box);
        TypeOver(dialog, box, field.typed);
        QVERIFY2(TextOf(box) != shown, field.name);  // typed
        QTest::keyClick(box, Qt::Key_Escape);
        QVERIFY2(dialog.isVisible(), field.name);
        QVERIFY2(!box->hasFocus() && dialog.focusWidget() == nullptr, field.name);
        QVERIFY2(TextOf(box) == shown,
                 qPrintable(QStringLiteral("%1: %2").arg(QLatin1String(field.name), TextOf(box))));
        QVERIFY2(field.get(*settings_) == setting, field.name);
        QTest::keyClick(&dialog, Qt::Key_Escape);  // no field being typed in
        QVERIFY2(!dialog.isVisible(), field.name);
        QVERIFY2(field.get(*settings_) == setting, field.name);

        dialog.show();
        QVERIFY(QTest::qWaitForWindowActive(&dialog));
        box->setFocus();
        QVERIFY2(box->hasFocus(), field.name);
        QTest::keyClick(box, Qt::Key_Escape);  // nothing typed
        QVERIFY2(!dialog.isVisible(), field.name);
        QVERIFY2(field.get(*settings_) == setting, field.name);
    }
}

void TestSettingsDialog::typedFields_thenTitleBarClose_dropped()
{
    // M23-01 (the owner, in the acceptance): typed in a field, neither
    // entered nor left, then the title bar's x: what was typed is dropped,
    // the setting and the field as they were. Hiding the dialog takes the
    // focus from the field (Qt, as the active window hides, on every
    // platform), which applied it: in 1.0.2, and in M23 on purpose.
    settings_->SetPreviewDisplayMode(DisplayMode::CustomScale);  // its scale enabled
    for (const TypedField& field : TypedFields()) {
        SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"));
        auto* box = Find<QWidget>(dialog, field.name);
        QVERIFY2(box != nullptr, field.name);
        const QVariant setting = field.get(*settings_);
        const QString shown = TextOf(box);
        TypeOver(dialog, box, field.typed);
        QVERIFY2(TextOf(box) != shown, field.name);              // typed
        QVERIFY2(field.get(*settings_) == setting, field.name);  // not yet
        dialog.close();
        QVERIFY2(!dialog.isVisible(), field.name);
        QVERIFY2(field.get(*settings_) == setting,
                 qPrintable(QStringLiteral("%1: %2").arg(QLatin1String(field.name),
                                                         field.get(*settings_).toString())));
        QVERIFY2(TextOf(box) == shown,
                 qPrintable(QStringLiteral("%1: %2").arg(QLatin1String(field.name), TextOf(box))));
    }
}

void TestSettingsDialog::typedFields_thenCloseClicked_applied()
{
    // M23-01: Close takes the focus first, and what was typed applies, as
    // leaving the field does; Esc and the title bar's x drop it (above).
    settings_->SetPreviewDisplayMode(DisplayMode::CustomScale);  // its scale enabled
    for (const TypedField& field : TypedFields()) {
        SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"));
        auto* box = Find<QWidget>(dialog, field.name);
        QVERIFY2(box != nullptr, field.name);
        TypeOver(dialog, box, field.typed);
        auto* buttons = dialog.findChild<QDialogButtonBox*>();
        QVERIFY(buttons != nullptr);
        QTest::mouseClick(buttons->button(QDialogButtonBox::Close), Qt::LeftButton);
        QVERIFY2(!dialog.isVisible(), field.name);
        QVERIFY2(field.get(*settings_) == field.applied,
                 qPrintable(QStringLiteral("%1: %2").arg(QLatin1String(field.name),
                                                         field.get(*settings_).toString())));
    }
}

void TestSettingsDialog::numberBoxes_firstItem_isTheSpecialValue()
{
    // Back to the system's size (no limit) in one step, the first of the
    // list. The spin box before went back step by step.
    settings_->SetFontSize(20);
    settings_->SetFilenameFontSize(20);
    settings_->SetReadingMaxWidth(1600);
    SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"));
    QSignalSpy changed(&dialog, &SettingsDialog::SettingsChanged);
    for (const NumberBox& box : NumberBoxes()) {
        auto* combo = Find<QComboBox>(dialog, box.name);
        QCOMPARE(combo->itemText(0), box.special);
        Choose(combo, 0);  // the first of the list
        QCOMPARE((settings_.get()->*box.get)(), 0);
        QCOMPARE(combo->currentText(), box.special);
    }
    QCOMPARE(changed.count(), 3);
}

void TestSettingsDialog::numberBoxes_outOfRangeOrNotANumber_keepTheValue()
{
    settings_->SetFontSize(14);
    settings_->SetFilenameFontSize(14);
    settings_->SetReadingMaxWidth(1600);
    SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"));
    QSignalSpy changed(&dialog, &SettingsDialog::SettingsChanged);
    for (const NumberBox& box : NumberBoxes()) {
        auto* combo = Find<QComboBox>(dialog, box.name);
        const int before = (settings_.get()->*box.get)();
        const QString shown = combo->currentText();
        for (const QString& text : box.rejected) {
            TypeInto(combo, text);
            QVERIFY2((settings_.get()->*box.get)() == before, qPrintable(text));
            QCOMPARE(combo->currentText(), shown);
        }
    }
    QCOMPARE(changed.count(), 0);
}

void TestSettingsDialog::numberBoxes_clicked_selectTheTextToTypeOver()
{
    // A click into the box selects its whole text: the digits typed take
    // the place of "System".
    SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"));
    ShowCategory(dialog, QStringLiteral("&General"));
    dialog.activateWindow();
    QVERIFY(QTest::qWaitForWindowActive(&dialog));
    QLineEdit* edit = Find<QComboBox>(dialog, "fontSizeCombo")->lineEdit();
    edit->setFocus(Qt::MouseFocusReason);  // as the press gives it
    QTest::mouseClick(edit, Qt::LeftButton, {}, QPoint(2, edit->height() / 2));
    QTRY_COMPARE(edit->selectedText(), QStringLiteral("Same as the System"));
    QTest::keyClicks(edit, QStringLiteral("16"));
    QTest::keyClick(edit, Qt::Key_Return);
    QCOMPARE(settings_->GetFontSize(), 16);
}

void TestSettingsDialog::numberBoxes_arrowKeysFromATypedValue_goToTheNearestInTheList()
{
    // From a value typed between those of the list (13 points): down to the
    // next larger, up to the next smaller; not to the first item.
    SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"));
    auto* combo = Find<QComboBox>(dialog, "fontSizeCombo");
    TypeInto(combo, QStringLiteral("13"));
    QCOMPARE(settings_->GetFontSize(), 13);
    QCOMPARE(combo->currentText(), QStringLiteral("13 pt"));
    QTest::keyClick(combo, Qt::Key_Down);
    QCOMPARE(settings_->GetFontSize(), 14);
    TypeInto(combo, QStringLiteral("13"));
    QTest::keyClick(combo, Qt::Key_Up);
    QCOMPARE(settings_->GetFontSize(), 12);
    TypeInto(combo, QStringLiteral("8"));  // the smallest: up is the system's
    QTest::keyClick(combo, Qt::Key_Up);
    QCOMPARE(settings_->GetFontSize(), 0);
}

void TestSettingsDialog::numberBoxes_numberWithGroupSeparatorOrUnit_appliesTheWholeNumber()
{
    // M16 code review: "1,600" applied 1 (the least, 100 pixels). The whole
    // number, with the locale's group separator; as shown, with its unit.
    SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"));
    auto* most = Find<QComboBox>(dialog, "readingMaxWidthCombo");
    TypeInto(most, QLocale().toString(1600));
    QCOMPARE(settings_->GetReadingMaxWidth(), 1600);
    TypeInto(most, QStringLiteral("1800 pixels"));
    QCOMPARE(settings_->GetReadingMaxWidth(), 1800);
    TypeInto(most, QStringLiteral("1700pixels"));
    QCOMPARE(settings_->GetReadingMaxWidth(), 1700);
    auto* font = Find<QComboBox>(dialog, "fontSizeCombo");
    TypeInto(font, QStringLiteral(" 15 pt "));
    QCOMPARE(settings_->GetFontSize(), 15);
    QCOMPARE(font->currentText(), QStringLiteral("15 pt"));
}

void TestSettingsDialog::numberBoxes_numberFollowedByMore_keepTheValue()
{
    // Only its digits taken before: "12.5" was 12 points, "1600x" 1600.
    settings_->SetFontSize(14);
    settings_->SetReadingMaxWidth(1600);
    SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"));
    QSignalSpy changed(&dialog, &SettingsDialog::SettingsChanged);
    auto* font = Find<QComboBox>(dialog, "fontSizeCombo");
    for (const QString& text : {QStringLiteral("12.5"), QStringLiteral("16abc"),
                                QStringLiteral("16 px"), QStringLiteral("1 6")}) {
        TypeInto(font, text);
        QVERIFY2(settings_->GetFontSize() == 14, qPrintable(text));
        QCOMPARE(font->currentText(), QStringLiteral("14 pt"));
    }
    auto* most = Find<QComboBox>(dialog, "readingMaxWidthCombo");
    for (const QString& text : {QStringLiteral("1600x"), QStringLiteral("1800 pt")}) {
        TypeInto(most, text);
        QVERIFY2(settings_->GetReadingMaxWidth() == 1600, qPrintable(text));
    }
    QCOMPARE(changed.count(), 0);
}

void TestSettingsDialog::numberBoxes_pageKeysFromATypedValue_goToTheNearestInTheList()
{
    // As up and down (M16 code review: PageDown went to the first item, the
    // system's size, as QComboBox does from no item).
    SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"));
    auto* combo = Find<QComboBox>(dialog, "fontSizeCombo");
    TypeInto(combo, QStringLiteral("13"));
    QTest::keyClick(combo, Qt::Key_PageDown);
    QCOMPARE(settings_->GetFontSize(), 14);
    TypeInto(combo, QStringLiteral("13"));
    QTest::keyClick(combo, Qt::Key_PageUp);
    QCOMPARE(settings_->GetFontSize(), 12);
}

void TestSettingsDialog::numberBoxes_altDown_opensTheListWithoutChanging()
{
    // Alt+Down opens the list (QComboBox), from a value typed too; it did
    // not, and stepped to the next value.
    SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"));
    ShowCategory(dialog, QStringLiteral("&General"));
    auto* combo = Find<QComboBox>(dialog, "fontSizeCombo");
    TypeInto(combo, QStringLiteral("13"));
    QTest::keyClick(combo, Qt::Key_Down, Qt::AltModifier);
    QCOMPARE(settings_->GetFontSize(), 13);
    QTRY_VERIFY(combo->view()->isVisible());
    combo->hidePopup();
    QCOMPARE(settings_->GetFontSize(), 13);
}

void TestSettingsDialog::numberBoxes_downFromAboveTheList_keepsTheValue()
{
    // Down goes to a larger value: from 3000 pixels, larger than all of the
    // list, it stays (M16 code review: it went down to 2400).
    SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"));
    auto* most = Find<QComboBox>(dialog, "readingMaxWidthCombo");
    TypeInto(most, QStringLiteral("3000"));
    QCOMPARE(settings_->GetReadingMaxWidth(), 3000);
    QSignalSpy changed(&dialog, &SettingsDialog::SettingsChanged);
    QTest::keyClick(most, Qt::Key_Down);
    QCOMPARE(settings_->GetReadingMaxWidth(), 3000);
    QCOMPARE(most->currentText(), QStringLiteral("3000 pixels"));
    QCOMPARE(changed.count(), 0);
    QTest::keyClick(most, Qt::Key_Up);  // up: the largest of the list
    QCOMPARE(settings_->GetReadingMaxWidth(), 2400);
}

void TestSettingsDialog::reading_widthNote_saysTheRangeOfTheLimit()
{
    // M16-01 (the owner): the limit can be typed from 100 to 20000 pixels,
    // far more than the list has; below the least it is the least, which
    // looked as if it was not taken. The note under the width says so.
    SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"));
    QWidget* stack = Find<QWidget>(dialog, "readingWidthRow")->parentWidget();
    QLabel* note = nullptr;
    for (QLabel* label : stack->findChildren<QLabel*>(Qt::FindDirectChildrenOnly)) {
        if (label->wordWrap()) {
            note = label;
        }
    }
    QVERIFY(note != nullptr);
    QVERIFY2(note->text().contains(QStringLiteral("(100 to 20000 pixels)")),
             qPrintable(note->text()));
}

void TestSettingsDialog::numberBoxes_draggedAcrossTheText_selectsWhatItWentOver()
{
    // The whole text is selected for a click, once the button is let go;
    // dragged across, what it went over (M16 code review: the whole text was
    // selected while the button was held, and the drag went on from its
    // start).
    SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"));
    ShowCategory(dialog, QStringLiteral("&General"));
    dialog.activateWindow();
    QVERIFY(QTest::qWaitForWindowActive(&dialog));
    QLineEdit* edit = Find<QComboBox>(dialog, "fontSizeCombo")->lineEdit();
    const QFontMetrics metrics(edit->font());
    const QString text = edit->text();  // "Same as the System"
    // Just after the first character, and the fourth.
    const auto after = [&](int characters) {
        return QPoint(2 + metrics.horizontalAdvance(text.left(characters)) + 1, edit->height() / 2);
    };
    const QPoint from = after(1);
    const QPoint to = after(4);
    const int first = edit->cursorPositionAt(from);
    const int last = edit->cursorPositionAt(to);
    QVERIFY2(first > 0 && last > first, qPrintable(QStringLiteral("%1, %2").arg(first).arg(last)));
    edit->setFocus(Qt::MouseFocusReason);  // as the press gives it
    QTest::mousePress(edit, Qt::LeftButton, {}, from);
    QCoreApplication::processEvents();  // the event loop between the press and the drag
    QTest::mouseMove(edit, to);
    QTest::mouseRelease(edit, Qt::LeftButton, {}, to);
    QCoreApplication::processEvents();
    QCOMPARE(edit->selectionStart(), first);
    QCOMPARE(edit->selectionLength(), last - first);
    // A click: the whole text.
    edit->clearFocus();
    edit->setFocus(Qt::MouseFocusReason);
    QTest::mouseClick(edit, Qt::LeftButton, {}, from);
    QTRY_COMPARE(edit->selectedText(), text);
}

void TestSettingsDialog::mouse_tab_afterTheShortcutsWithTheModesSideBySide()
{
    // docs/milestones/M26-shortcuts-and-mouse.md, 圖 2: the preview mode's
    // lists and the reading mode's side by side under their titles, in the
    // rows of the figure. The reading mode has no click or wheel of its
    // own: its half of those rows is empty. The wheel and the click were on
    // the preview mode's tab before. No horizontal scrolling, which does
    // nothing, as in 1.0 (M26-08).
    SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"), shortcuts_.get());
    ShowCategory(dialog, QStringLiteral("&Mouse"));
    const QWidget* page = CategoryPage(dialog, QStringLiteral("&Mouse"));
    QVERIFY(page != nullptr);
    const QWidget* content = page->findChild<QWidget*>(QStringLiteral("settingsPageContent"));
    QVERIFY(content != nullptr);
    const auto left = [content](const QWidget* widget) {
        return widget->mapTo(content, QPoint()).x();
    };
    const auto top = [content](const QWidget* widget) {
        return widget->mapTo(content, QPoint()).y();
    };
    const QLabel* preview_title = Find<QLabel>(dialog, "mousePreviewTitle");
    const QLabel* reading_title = Find<QLabel>(dialog, "mouseReadingTitle");
    QCOMPARE(preview_title->text(), QStringLiteral("Preview Mode"));
    QCOMPARE(reading_title->text(), QStringLiteral("Reading Mode"));
    QVERIFY(preview_title->font().bold());
    const QList<std::tuple<QString, const char*, const char*>> rows{
        {QStringLiteral("&Click:"), "clickLayoutCombo", nullptr},
        {QStringLiteral("Doub&le-click:"), "previewDoubleClickCombo", "readingDoubleClickCombo"},
        {QStringLiteral("M&iddle button:"), "previewMiddleClickCombo", "readingMiddleClickCombo"},
        {QStringLiteral("Rig&ht button:"), "previewRightClickCombo", "readingRightClickCombo"},
        {QStringLiteral("&Back button:"), "previewBackButtonCombo", "readingBackButtonCombo"},
        {QStringLiteral("F&orward button:"), "previewForwardButtonCombo",
         "readingForwardButtonCombo"},
        {QStringLiteral("&Wheel:"), "wheelCombo", nullptr},
    };
    QComboBox* click = Find<QComboBox>(dialog, "clickLayoutCombo");
    QTRY_COMPARE(left(click), left(preview_title));
    // The reading mode's column right of the preview mode's; each list as
    // wide as the others.
    QVERIFY(left(reading_title) >= left(click) + click->width());
    int above = top(preview_title) + preview_title->height();
    for (const auto& [label, preview_name, reading_name] : rows) {
        QComboBox* preview = Find<QComboBox>(dialog, preview_name);
        QVERIFY2(page->isAncestorOf(preview), preview_name);
        QCOMPARE(LabelOf(preview), label);
        QCOMPARE(left(preview), left(preview_title));
        QCOMPARE(preview->width(), click->width());
        QVERIFY2(top(preview) >= above, preview_name);  // below the row before
        above = top(preview) + preview->height();
        if (reading_name == nullptr) {
            continue;
        }
        QComboBox* reading = Find<QComboBox>(dialog, reading_name);
        QCOMPARE(LabelOf(reading), label);  // in the same row
        QCOMPARE(top(reading), top(preview));
        QCOMPARE(left(reading), left(reading_title));
        QCOMPARE(reading->width(), click->width());
    }
    QCOMPARE(page->findChildren<QComboBox*>().size(), 12);  // nothing else in the rows
    QVERIFY(dialog.findChild<QComboBox*>(QStringLiteral("horizontalWheelCombo")) == nullptr);
    // The thumbnail mode's side buttons go back and forward, as before: said
    // under the side buttons.
    QLabel* thumbnail_note = Find<QLabel>(dialog, "thumbnailSideButtonsNote");
    QCOMPARE(thumbnail_note->text(),
             QStringLiteral("In the thumbnail mode, the side buttons go back and forward."));
    QCOMPARE(LabelOf(thumbnail_note), QStringLiteral("F&orward button:"));
    // Not on the preview mode's tab (its control bars on General since M28).
    QCOMPARE(Groups(dialog, QStringLiteral("&Preview Mode")),
             (QStringList{QStringLiteral("Display")}));
    QVERIFY(dialog.findChild<QCheckBox*>(QStringLiteral("clickToTurnCheck")) == nullptr);
}

void TestSettingsDialog::mouse_tab_oddOrEvenWidth_listsAsWide()
{
    // The two halves of a row as wide at any width: an odd pixel goes to
    // neither (M26; on macOS the preview mode's lists had one more).
    SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"), shortcuts_.get());
    ShowCategory(dialog, QStringLiteral("&Mouse"));
    const QWidget* page = CategoryPage(dialog, QStringLiteral("&Mouse"));
    QVERIFY(page != nullptr);
    const QComboBox* click = Find<QComboBox>(dialog, "clickLayoutCombo");
    const QList<QComboBox*> lists = page->findChildren<QComboBox*>();
    QCOMPARE(lists.size(), 12);
    for (const int wider : {0, 1}) {  // one of them odd
        const int width = page->width();
        dialog.resize(dialog.width() + wider, dialog.height());
        QTRY_COMPARE(page->width(), width + wider);
        for (const QComboBox* list : lists) {
            QCOMPARE(list->width(), click->width());
        }
    }
}

void TestSettingsDialog::mouse_actionLists_noneThenTheModeThenEachGroupApart()
{
    // 圖 2 (3): none first, or for the right button the context menu, which
    // has no none; then the mode's actions and the others as the shortcuts'
    // tab lists them (設計重點 3.1), each group apart (M26.5, 設計重點 2.3): the
    // global ones, the file operations, the bookmarks and the animation's.
    // All of them, as with Show All pressed. Before each group its name as
    // the shortcuts' page has it, bold and not chosen, where a line was
    // (R2-U143, M32.5).
    SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"), shortcuts_.get());
    const QTreeWidget* tree = Find<QTreeWidget>(dialog, "shortcutTree");
    // The actions of a group on the shortcuts' tab, listed or not: their
    // names, with what the rows keep for them.
    const auto listed = [tree](const QString& group) {
        QStringList rows;
        for (int i = 0; i < tree->topLevelItemCount(); ++i) {
            const QTreeWidgetItem* each = tree->topLevelItem(i);
            for (int j = 0; each->text(0) == group && j < each->childCount(); ++j) {
                rows << QStringLiteral("%1 %2")
                            .arg(each->child(j)->text(0))
                            .arg(each->child(j)->data(0, Qt::UserRole + 1).toInt());
            }
        }
        return rows;
    };
    const auto title = [](const QString& group) {
        return QStringList{QStringLiteral("[%1]").arg(group)};
    };
    const QStringList others =
        title(QStringLiteral("Global")) + listed(QStringLiteral("Global")) +
        title(QStringLiteral("File Operations")) + listed(QStringLiteral("File Operations")) +
        title(QStringLiteral("Bookmarks")) + listed(QStringLiteral("Bookmarks")) +
        title(QStringLiteral("Animation")) + listed(QStringLiteral("Animation"));
    // 圖 1; M28 the location field, M28.5 the folder tree and immersive mode,
    // M29.5 redoing, M30 the whole reading history and the user guide (M30-09).
    QCOMPARE(others.size(), 4 + 24 + 11 + 3 + 8);
    for (const MouseList& each : MouseLists()) {
        const QComboBox* list = Find<QComboBox>(dialog, each.name);
        QStringList items;
        for (int i = 0; i < list->count(); ++i) {
            const Qt::ItemFlags flags = list->model()->flags(list->model()->index(i, 0));
            if (!flags.testFlag(Qt::ItemIsEnabled)) {
                items << QStringLiteral("[%1]").arg(list->itemText(i));  // a group's name
                QVERIFY2(list->itemData(i, Qt::FontRole).value<QFont>().bold(),
                         qPrintable(list->itemText(i)));
                QVERIFY(!flags.testFlag(Qt::ItemIsSelectable));
            } else {
                items << QStringLiteral("%1 %2")
                             .arg(list->itemText(i))
                             .arg(list->itemData(i).toInt());
            }
        }
        const bool preview = each.mode == KeyContext::PreviewMode;
        const QStringList mode =
            listed(preview ? QStringLiteral("Preview Mode") : QStringLiteral("Reading Mode"));
        QCOMPARE(mode.size(), preview ? 27 : 16);  // the flips too (M27, 設計重點 6.3)
        const QString first = each.input == MouseInput::RightClick ? QStringLiteral("Context Menu")
                                                                   : QStringLiteral("None");
        QCOMPARE(items, QStringList{first + QStringLiteral(" -1")} +
                            title(preview ? QStringLiteral("Preview Mode")
                                          : QStringLiteral("Reading Mode")) +
                            mode + others);
    }
}

void TestSettingsDialog::mouse_actionLists_keysAndWheelPassOverTheGroupNames()
{
    // R2-U143 (M32.5): a group's name is not chosen. ↓ from none goes to the
    // first action, past the name of its group, ↑ back to none; the wheel
    // as the keys, the list with the focus (pages_wheelOverASetting_
    // scrollsThePage).
    SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"), shortcuts_.get());
    ShowCategory(dialog, QStringLiteral("&Mouse"));
    dialog.activateWindow();
    QVERIFY(QTest::qWaitForWindowActive(&dialog));
    QComboBox* list = Find<QComboBox>(dialog, "readingDoubleClickCombo");
    QVERIFY(list != nullptr);
    QVERIFY(list->count() > 2);
    QCOMPARE(list->itemText(1), QStringLiteral("Reading Mode"));  // its group's name
    QVERIFY(!list->model()->flags(list->model()->index(1, 0)).testFlag(Qt::ItemIsEnabled));
    list->setCurrentIndex(0);  // none
    list->setFocus(Qt::MouseFocusReason);
    QTest::keyClick(list, Qt::Key_Down);
    QCOMPARE(list->currentIndex(), 2);
    QVERIFY(list->currentData().toInt() >= 0);  // an action
    QTest::keyClick(list, Qt::Key_Up);
    QCOMPARE(list->currentIndex(), 0);
    const auto wheel = [list](int delta) {
        const QPointF at(list->width() / 2.0, list->height() / 2.0);
        QWheelEvent event(at, list->mapToGlobal(at), QPoint(), QPoint(0, delta), Qt::NoButton,
                          Qt::NoModifier, Qt::NoScrollPhase, false);
        QSpontaneKeyEvent::setSpontaneous(&event);
        QCoreApplication::instance()->notify(list, &event);
    };
    wheel(-120);  // down
    QCOMPARE(list->currentIndex(), 2);
    wheel(120);  // up
    QCOMPARE(list->currentIndex(), 0);
}

void TestSettingsDialog::mouse_actionLists_groupNamesBoldInTheListsFont()
{
    // R2-U143 (M32.5): a group's name bold, in the list's size: the popup
    // takes an item's font as it is, not with the list's (QComboMenuDelegate),
    // so a font with only bold came out in the application's size. Again
    // when the interface's size changes.
    ApplyTheme(ThemePreference::Dark);  // the program's style
    ApplyFontSize(24);
    const auto restore = qScopeGuard([] { ApplyFontSize(0); });
    SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"), shortcuts_.get());
    ShowCategory(dialog, QStringLiteral("&Mouse"));
    QComboBox* list = Find<QComboBox>(dialog, "readingDoubleClickCombo");
    QVERIFY(list != nullptr);
    QCOMPARE(list->itemText(1), QStringLiteral("Reading Mode"));
    const auto title_font = [list] {
        return list->itemData(1, Qt::FontRole).value<QFont>();
    };
    QTRY_COMPARE(list->font().pointSize(), 24);
    QVERIFY(title_font().bold());
    QCOMPARE(title_font().pointSize(), 24);
    ApplyFontSize(32);
    QTRY_COMPARE(list->font().pointSize(), 32);
    QTRY_COMPARE(title_font().pointSize(), 32);
    QVERIFY(title_font().bold());
}

void TestSettingsDialog::mouse_changes_areWrittenAndSignalled()
{
    // 表 2: each written at once, as on the other tabs.
    SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"));
    QSignalSpy changed(&dialog, &SettingsDialog::SettingsChanged);
    const auto texts = [](const QComboBox* combo) {
        QStringList items;
        for (int i = 0; i < combo->count(); ++i) {
            items << combo->itemText(i);
        }
        return items;
    };

    // The click (設計重點 4.1): its halves by the reading direction
    // (M26-05, the owner).
    QComboBox* click = Find<QComboBox>(dialog, "clickLayoutCombo");
    QCOMPARE(texts(click), (QStringList{QStringLiteral("Same as the Reading Direction"),
                                        QStringLiteral("Click Anywhere for the Next Page"),
                                        QStringLiteral("Don't Turn Pages")}));
    QCOMPARE(click->currentData(), QVariant(static_cast<int>(ClickLayout::ByReadingDirection)));
    for (const ClickLayout layout :
         {ClickLayout::AnywhereNext, ClickLayout::None, ClickLayout::ByReadingDirection}) {
        Choose(click, static_cast<int>(layout));
        QCOMPARE(settings_->GetPreviewClickLayout(), layout);
    }
    QCOMPARE(changed.count(), 3);

    // Each list of each mode: an action of the mode, a global one, none.
    for (const MouseList& each : MouseLists()) {
        QComboBox* list = Find<QComboBox>(dialog, each.name);
        const KeyAction own =
            each.mode == KeyContext::PreviewMode ? KeyAction::LastImage : KeyAction::ScrollToBottom;
        for (const int data : {static_cast<int>(own), static_cast<int>(KeyAction::Refresh), -1}) {
            Choose(list, data);
            QCOMPARE(MouseActionData(*settings_, each.mode, each.input), data);
        }
    }
    QCOMPARE(changed.count(), 3 + 30);

    // The wheel, as before.
    QComboBox* wheel = Find<QComboBox>(dialog, "wheelCombo");
    QCOMPARE(texts(wheel), (QStringList{QStringLiteral("Turn the Page"), QStringLiteral("Zoom")}));
    Choose(wheel, true);
    QVERIFY(settings_->GetPreviewWheelZooms());
    QCOMPARE(changed.count(), 3 + 30 + 1);
}

void TestSettingsDialog::mouse_clicksTurnPages_doubleClickGreyedOutWithItsNote()
{
    // 設計重點 3.2, 圖 2 (4): while a click turns pages, a quick second click
    // turns another page; the preview mode's double click is greyed out, its
    // note always shown. The row's letter goes to a list that takes the
    // focus: the reading mode's then.
    SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"), shortcuts_.get());
    ShowCategory(dialog, QStringLiteral("&Mouse"));
    QComboBox* click = Find<QComboBox>(dialog, "clickLayoutCombo");
    QComboBox* preview = Find<QComboBox>(dialog, "previewDoubleClickCombo");
    QComboBox* reading = Find<QComboBox>(dialog, "readingDoubleClickCombo");
    QLabel* note = Find<QLabel>(dialog, "doubleClickNote");
    QCOMPARE(note->text(),
             QStringLiteral("When clicks turn pages, clicking twice turns two pages."));
    QCOMPARE(LabelOf(note), QStringLiteral("Doub&le-click:"));  // under its row
    const QFormLayout* form = FormOf(preview);
    QVERIFY(form != nullptr);
    const auto* label = qobject_cast<const QLabel*>(
        form->itemAt(FormRow(form, preview), QFormLayout::LabelRole)->widget());
    QVERIFY(label != nullptr);
    const QList<std::pair<ClickLayout, bool>> layouts{{ClickLayout::ByReadingDirection, false},
                                                      {ClickLayout::None, true},
                                                      {ClickLayout::ByReadingDirection, false},
                                                      {ClickLayout::AnywhereNext, false},
                                                      {ClickLayout::None, true}};
    for (const auto& [layout, enabled] : layouts) {
        Choose(click, static_cast<int>(layout));
        QCOMPARE(preview->isEnabled(), enabled);
        QVERIFY(reading->isEnabled());
        QVERIFY(note->isVisible());
        QCOMPARE(label->buddy(), static_cast<QWidget*>(enabled ? preview : reading));
    }
    // So from the start.
    settings_->SetPreviewClickLayout(ClickLayout::AnywhereNext);
    SettingsDialog turning(*settings_, QStringLiteral("zh-TW"));
    QVERIFY(!Find<QComboBox>(turning, "previewDoubleClickCombo")->isEnabled());
    settings_->SetPreviewClickLayout(ClickLayout::None);
    SettingsDialog not_turning(*settings_, QStringLiteral("zh-TW"));
    QVERIFY(Find<QComboBox>(not_turning, "previewDoubleClickCombo")->isEnabled());
}

}  // namespace tsuzuku

QTEST_MAIN(tsuzuku::TestSettingsDialog)
#include "test_SettingsDialog.moc"
