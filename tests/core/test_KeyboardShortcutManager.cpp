#include <QAction>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSet>
#include <QSignalSpy>
#include <QTest>

#include <algorithm>

#include "ShortcutKeys.h"
#include "core/KeyboardShortcutManager.h"

namespace tsuzuku {

class TestKeyboardShortcutManager : public QObject {
    Q_OBJECT

private slots:
    void defaults_noSettings_followProjectPlan();
    void defaults_fileManagement_followExplorer();
    void defaults_newFolder_followsExplorer();
    void defaults_animation_playStepAndSpeed();
    void defaults_keysFormerlyFixedAndNew_followTableOne();
    void defaults_groups_haveTheirActionsAndKeys();
    void defaults_performanceInformation_noKey();
    void defaults_flip_hAndVInThePreviewModeOnly();
    void defaults_everyContext_haveNoConflicts();
    void names_toAndFromText_roundTrip();
    void contextsIn_eachMode_haveEachActionOnce();
    void contextOf_anActionWhereAModeIs_isTheContextWithItsKeys();
    void getConflicts_sameContext_isReported();
    void getConflicts_modeAgainstGlobal_isReported();
    void getConflicts_betweenModes_isAllowed();
    void getConflicts_animation_withThePreviewAndReadingModesOnly();
    void getConflicts_global_withEveryContext();
    void getConflicts_emptySequence_hasNone();
    void getConflicts_chordStartingWithAnother_isReported();
    void getConflicts_everyKeyOfAnAction_isChecked();
    void overlaps_equalOrTheBeginning_only();
    void overlaps_theTwoEnterKeys_areOneKey();
    void getAction_keypadEnter_findsTheMainOnes();
    void setShortcuts_conflict_isRefused();
    void setShortcuts_actionNotInContext_isRefused();
    void setShortcuts_freeKeys_updateActionsAndSignal();
    void setShortcuts_moreThanThree_isRefused();
    void setShortcuts_keysConflictingWithEachOther_isRefused();
    void setShortcuts_none_removesTheKeys();
    void setShortcuts_keypadEnter_isKeptAsTheMainOne();
    void removeShortcut_oneOfTheKeys_keepsTheOthers();
    void createAction_globalAndMode_setsShortcutContextAndName();
    void createAction_sharedActionInAMode_hasItsKeysInTheView();
    void createAction_mainEnter_alsoTakesTheKeypads();
    void getAction_anyOfTheKeys_findsTheAction();
    void loadFromSettings_override_isApplied();
    void loadFromSettings_emptyString_removesShortcut();
    void loadFromSettings_invalidSequence_keepsDefault();
    void loadFromSettings_unknownNames_areReported();
    void loadFromSettings_wrongTypes_areReported();
    void load_arrayOfAThousandKeys_readsTheFirstOnes();
    void load_thousandsOfUnknownActions_listsAThousand();
    void loadFromSettings_conflictWithADefault_keepsTheUsersAndTheDefaultGoes();
    void loadFromSettings_conflictBetweenChanges_oneKeepsItsDefault();
    void load_changeBackToItsDefaultThenWanted_bothChangesSoOneKeepsItsDefault();
    void load_conflictWithAChangeAndADefault_namesTheChange();
    void load_issues_sayWhatWasLeftOutAndWhy();
    void load_changeGoneBackAfterTakingADefault_theDefaultStays();
    void loadFromSettings_swap_isApplied();
    void load_array_givesTheKeysInOrder();
    void load_emptyArray_removesTheKeys();
    void load_arrayEntriesNotKeys_areLeftOut();
    void load_arrayOfNoKeys_keepsTheDefault();
    void load_arrayRepeatingAKey_leavesTheRepeatOut();
    void load_arrayOfMoreThanThree_keepsTheFirstThree();
    void load_changeWithSeveralKeys_takesEachDefaultItHas();
    void load_changesSharingOneKey_oneKeepsAllItsDefaults();
    void load_changeWithOneOfSeveralDefaults_theActionKeepsItsOthers();
    void load_keypadEnter_readAsTheMainOne();
    void resetContext_andResetToDefaults_restoreDefaults();
    void saveToSettings_defaults_isEmpty();
    void saveToSettings_changedAndRemoved_keepsOnlyThoseRemovedAsEmpty();
    void saveToSettings_severalKeys_writesAnArray();
    void saveToSettings_loadedAgain_givesTheSameShortcuts();
    void saveToSettings_previous_keepsWhatThisVersionDoesNotKnow();
    void saveToSettings_newerVersionNotAWholeNumber_keptAsWritten();
    void saveToSettings_everyActionAndKindOfKey_readBackTheSame();
    void load_everyActionAndKindOfKey_writtenBackTheSame();
    void load_settingsOf1_0_readAsBeforeAndWrittenWithTheVersion();
    void load_earlierVersion_asTableTwo_data();
    void load_earlierVersion_asTableTwo();
    void load_earlierVersion_everyActionSetOnce_movedFromEachMode();
    void load_earlierVersion_stringsOf1_0AndArraysOf1_1_0_bothConverted();
    void load_earlierVersion_moreThanThreeTogether_theFirstThreeKept();
    void load_earlierVersion_conflictAfterwards_asWhenReading();
    void load_earlierVersion_altUpGivenToUp_staysWithIt();
    void load_earlierVersion_newNamesToo_theNewOnesKept();
    void load_earlierVersion_contextNotAnObject_stillConverted();
    void load_versionOfThisOneOrLater_notConverted();
    void load_earlierVersion_notesWhatWasConverted();
    void saveToSettings_earlierVersionLoaded_onlyTheNewNamesAndTheVersion();
    void getDefaultShortcuts_afterAChange_areStillTheDefaults();
    void hasAction_theActionsOfTheContext_withOrWithoutAKey();
};

namespace {

QKeySequence Keys(const char* text)
{
    return QKeySequence::fromString(QString::fromLatin1(text), QKeySequence::PortableText);
}

QJsonObject Json(const char* text)
{
    return QJsonDocument::fromJson(QByteArray(text)).object();
}

// The keys of an action as text, "; " between them, as
// QKeySequence::listToString() writes them.
QString Text(const QList<QKeySequence>& sequences)
{
    return QKeySequence::listToString(sequences, QKeySequence::PortableText);
}

// The keys of text written as Text() writes them; none for "".
QList<QKeySequence> KeyList(const char* text)
{
    const QString list = QString::fromLatin1(text);
    return list.isEmpty() ? QList<QKeySequence>()
                          : QKeySequence::listFromString(list, QKeySequence::PortableText);
}

}  // namespace

void TestKeyboardShortcutManager::defaults_noSettings_followProjectPlan()
{
    const KeyboardShortcutManager manager;
    // Alt+F4 first, the key the menu shows (M26.5, 設計重點 1.4).
    QCOMPARE(manager.GetShortcuts(KeyContext::Global, KeyAction::Quit), KeyList("Alt+F4; Ctrl+Q"));
    QCOMPARE(manager.GetShortcut(KeyContext::Global, KeyAction::OpenFolder), Keys("Ctrl+Shift+O"));
    QCOMPARE(manager.GetShortcut(KeyContext::Global, KeyAction::GoUp), Keys("Backspace"));
    // As a browser's and the file explorer's (docs/milestones/M28-layout.md,
    // 設計重點 8).
    QCOMPARE(manager.GetShortcuts(KeyContext::Global, KeyAction::FocusLocation),
             KeyList("Ctrl+L; Alt+D"));
    QCOMPARE(manager.GetShortcut(KeyContext::Global, KeyAction::GoBack), Keys("Alt+Left"));
    QCOMPARE(manager.GetShortcut(KeyContext::Global, KeyAction::Refresh), Keys("F5"));
    QCOMPARE(manager.GetShortcut(KeyContext::Global, KeyAction::Settings), Keys("Ctrl+,"));
    QVERIFY(manager.GetShortcut(KeyContext::Global, KeyAction::OpenExternally).isEmpty());
    // None, set in the shortcuts tab (docs/milestones/M28.5-left-bar.md,
    // 設計重點 10.2).
    QVERIFY(manager.GetShortcuts(KeyContext::Global, KeyAction::ToggleFolderTree).isEmpty());
    // Beside F11 (設計重點 11.1, 待確認問題 8 的 A).
    QCOMPARE(manager.GetShortcuts(KeyContext::Global, KeyAction::ToggleImmersiveMode),
             KeyList("Shift+F11"));
    QCOMPARE(manager.GetShortcut(KeyContext::Global, KeyAction::Rename), Keys("F2"));
    // → and ←, turning the pages as viewer.arrow_keys says, and PageDown and
    // PageUp the next and the previous page (M26.5; → and PageDown the next
    // page before).
    QCOMPARE(manager.GetShortcut(KeyContext::PreviewMode, KeyAction::TurnPageRight), Keys("Right"));
    QCOMPARE(manager.GetShortcut(KeyContext::PreviewMode, KeyAction::TurnPageLeft), Keys("Left"));
    QCOMPARE(manager.GetShortcuts(KeyContext::PreviewMode, KeyAction::NextImage),
             KeyList("PgDown"));
    QCOMPARE(manager.GetShortcuts(KeyContext::PreviewMode, KeyAction::PreviousImage),
             KeyList("PgUp"));
    // The folders beside, of the three modes since M26.5 (M9.5 the
    // thumbnail mode's, as the preview mode's): Alt+↓ and Alt+↑, as Back and
    // Forward have Alt (M26.5-02); Ctrl+→ and Ctrl+← before.
    QCOMPARE(manager.GetShortcuts(KeyContext::Global, KeyAction::NextFolder), KeyList("Alt+Down"));
    QCOMPARE(manager.GetShortcuts(KeyContext::Global, KeyAction::PreviousFolder),
             KeyList("Alt+Up"));
    QCOMPARE(manager.GetShortcut(KeyContext::PreviewMode, KeyAction::PageDown), Keys("Space"));
    QCOMPARE(manager.GetShortcut(KeyContext::PreviewMode, KeyAction::PageUp), Keys("Shift+Space"));
    QCOMPARE(manager.GetShortcut(KeyContext::PreviewMode, KeyAction::ScrollDown), Keys("Down"));
    QCOMPARE(manager.GetShortcut(KeyContext::PreviewMode, KeyAction::ScrollUp), Keys("Up"));
    QCOMPARE(manager.GetShortcut(KeyContext::Global, KeyAction::ZoomIn), Keys("Ctrl+="));
    QCOMPARE(manager.GetShortcut(KeyContext::Global, KeyAction::ZoomOut), Keys("Ctrl+-"));
    QCOMPARE(manager.GetShortcut(KeyContext::PreviewMode, KeyAction::ToggleControlBars),
             Keys("Tab"));
    QCOMPARE(manager.GetShortcut(KeyContext::ThumbnailMode, KeyAction::OpenSelected),
             Keys("Return"));
    QCOMPARE(manager.GetShortcut(KeyContext::ReadingMode, KeyAction::PageUp), Keys("Shift+Space"));
    QCOMPARE(manager.GetShortcut(KeyContext::ReadingMode, KeyAction::GoToPage), Keys("Ctrl+G"));
    // M18: bookmarking the location (Ctrl+D), as a browser does.
    QCOMPARE(manager.GetShortcut(KeyContext::Global, KeyAction::AddBookmark), Keys("Ctrl+D"));
    QCOMPARE(manager.GetShortcut(KeyContext::Global, KeyAction::ToggleBookmarksBar),
             Keys("Ctrl+Shift+B"));
    // Chrome's Ctrl+Shift+O opens a folder: none.
    QVERIFY(manager.GetShortcut(KeyContext::Global, KeyAction::BookmarkManager).isEmpty());
    // M10-03: the new folder (Ctrl+Shift+N) too; M18 the bookmarks; M26.5
    // zooming and the folders beside, of the modes before; M28 the location
    // field; M28.5 the folder tree and immersive mode; M29.5 redoing; M30 the
    // whole reading history (Ctrl+H, as the browsers') and the user guide
    // (F1, as Windows programs', M30-09).
    QCOMPARE(manager.GetAllShortcuts(KeyContext::Global).size(), std::size_t{38});
    QCOMPARE(manager.GetShortcut(KeyContext::Global, KeyAction::AllReadingHistory), Keys("Ctrl+H"));
    QCOMPARE(KeyActionName(KeyAction::AllReadingHistory), QStringLiteral("all_reading_history"));
    QCOMPARE(manager.GetShortcut(KeyContext::Global, KeyAction::UserGuide), Keys("F1"));
    QCOMPARE(KeyActionName(KeyAction::UserGuide), QStringLiteral("user_guide"));
    // M7 (project_plan v2.26): Space, Shift+Space, Down, Up and Tab too; M12
    // the six of the animations; M13-01 the shift after; M13-02 the cover
    // and the wide pages alone; M13-03 autoplay and loop, without a key; M14
    // the scale typed in, without a key; M26 leaving the mode. M26.5:
    // zooming and the folders global, the animation's apart; turning the
    // page right and left. M27: mirroring it either way.
    QCOMPARE(manager.GetAllShortcuts(KeyContext::PreviewMode).size(), std::size_t{27});
    QVERIFY(manager.GetShortcut(KeyContext::PreviewMode, KeyAction::InputZoom).isEmpty());
    QVERIFY(
        manager.GetShortcut(KeyContext::Animation, KeyAction::ToggleAnimationAutoplay).isEmpty());
    QVERIFY(manager.GetShortcut(KeyContext::Animation, KeyAction::ToggleAnimationLoop).isEmpty());
    QCOMPARE(manager.GetShortcut(KeyContext::PreviewMode, KeyAction::ToggleFirstPageSingle),
             Keys("C"));
    QCOMPARE(manager.GetShortcut(KeyContext::PreviewMode, KeyAction::ToggleWidePageSingle),
             Keys("W"));
    QCOMPARE(manager.GetShortcut(KeyContext::PreviewMode, KeyAction::ShiftPagePairing),
             Keys("Shift+D"));
    QCOMPARE(manager.GetShortcut(KeyContext::PreviewMode, KeyAction::ShiftPagePairingAfter),
             Keys("Ctrl+Shift+D"));
    // M16.6: the search; M26.5 the size and the folders global.
    QCOMPARE(manager.GetAllShortcuts(KeyContext::ThumbnailMode).size(), std::size_t{9});
    QCOMPARE(manager.GetShortcut(KeyContext::ThumbnailMode, KeyAction::Search), Keys("Ctrl+F"));
    // M29: the groups of the results, no key at first.
    QVERIFY(manager.GetShortcuts(KeyContext::ThumbnailMode, KeyAction::ExpandAllGroups).isEmpty());
    QVERIFY(
        manager.GetShortcuts(KeyContext::ThumbnailMode, KeyAction::CollapseAllGroups).isEmpty());
    // M14: → ←, the page width, Tab, and the width typed in without a key.
    QCOMPARE(manager.GetShortcut(KeyContext::ReadingMode, KeyAction::NextImage), Keys("Right"));
    QCOMPARE(manager.GetShortcut(KeyContext::ReadingMode, KeyAction::PreviousImage), Keys("Left"));
    QCOMPARE(manager.GetShortcut(KeyContext::ReadingMode, KeyAction::ZoomFit), Keys("Ctrl+0"));
    QCOMPARE(manager.GetShortcut(KeyContext::ReadingMode, KeyAction::ToggleControlBars),
             Keys("Tab"));
    QVERIFY(manager.GetShortcut(KeyContext::ReadingMode, KeyAction::InputZoom).isEmpty());
    // M14-01: the original size, as in the preview mode.
    QCOMPARE(manager.GetShortcut(KeyContext::ReadingMode, KeyAction::ZoomOriginal), Keys("Ctrl+1"));
    QCOMPARE(manager.GetShortcut(KeyContext::ReadingMode, KeyAction::SwitchDisplayMode), Keys("M"));
    // 19, the animation's 8 (M16.5), leaving the mode (M26); M26.5 zooming
    // and the folders global, the animation's apart.
    QCOMPARE(manager.GetAllShortcuts(KeyContext::ReadingMode).size(), std::size_t{16});
    // The animation's, of the preview mode (M12) and the reading mode
    // (M16.5, 閱讀模式的動畫), one group since M26.5.
    QCOMPARE(manager.GetAllShortcuts(KeyContext::Animation).size(), std::size_t{8});
}

void TestKeyboardShortcutManager::defaults_animation_playStepAndSpeed()
{
    // M12 (docs/milestones/M12-animation.md, 介面): P, the period and the
    // comma, the brackets; keys free in the preview mode and globally, and
    // in the reading mode (M16.5), whose animation's they are too (M26.5).
    const KeyboardShortcutManager manager;
    const auto shortcut = [&manager](KeyAction action) {
        return manager.GetShortcut(KeyContext::Animation, action);
    };
    QCOMPARE(shortcut(KeyAction::ToggleAnimation), QKeySequence(Qt::Key_P));
    QCOMPARE(shortcut(KeyAction::NextFrame), QKeySequence(Qt::Key_Period));
    QCOMPARE(shortcut(KeyAction::PreviousFrame), QKeySequence(Qt::Key_Comma));
    QCOMPARE(shortcut(KeyAction::SpeedUpAnimation), QKeySequence(Qt::Key_BracketRight));
    QCOMPARE(shortcut(KeyAction::SlowDownAnimation), QKeySequence(Qt::Key_BracketLeft));
    QCOMPARE(shortcut(KeyAction::ResetAnimationSpeed), QKeySequence(Qt::Key_Backslash));  // M12-01
    for (const KeyAction action : {KeyAction::ToggleAnimation, KeyAction::NextFrame,
                                   KeyAction::PreviousFrame, KeyAction::SpeedUpAnimation,
                                   KeyAction::SlowDownAnimation, KeyAction::ResetAnimationSpeed}) {
        QCOMPARE(manager.GetConflicts(KeyContext::Animation, shortcut(action), action).size(), 0);
    }
    QCOMPARE(KeyActionName(KeyAction::ToggleAnimation), QStringLiteral("toggle_animation"));
    QCOMPARE(KeyActionName(KeyAction::SpeedUpAnimation), QStringLiteral("speed_up_animation"));
    QCOMPARE(KeyActionFromName(QStringLiteral("previous_frame")), KeyAction::PreviousFrame);
    QCOMPARE(KeyActionName(KeyAction::ResetAnimationSpeed),
             QStringLiteral("reset_animation_speed"));
}

void TestKeyboardShortcutManager::defaults_keysFormerlyFixedAndNew_followTableOne()
{
    // M26 (docs/milestones/M26-shortcuts-and-mouse.md, 表 1): the keys the
    // views had fixed, Alt+Enter, Ctrl++. Ctrl++ is also Ctrl and the
    // keypad's +, as Qt looks again without the keypad; Return is both Enter
    // keys (M26-01). Zooming as the thumbnail size had it since M26.5 (表 1):
    // the three modes' (+ and - alone, of the preview and the reading mode
    // in M26, none).
    const KeyboardShortcutManager manager;
    const auto keys = [&manager](KeyContext context, KeyAction action) {
        return Text(manager.GetShortcuts(context, action));
    };
    QCOMPARE(keys(KeyContext::Global, KeyAction::ToggleFullscreen),
             QStringLiteral("F11; Alt+Return"));
    QCOMPARE(keys(KeyContext::ThumbnailMode, KeyAction::OpenSelected), QStringLiteral("Return"));
    QCOMPARE(keys(KeyContext::Global, KeyAction::ZoomIn), QStringLiteral("Ctrl+=; Ctrl++"));
    QCOMPARE(keys(KeyContext::Global, KeyAction::ZoomOut), QStringLiteral("Ctrl+-"));
    // PageDown and PageUp (with → and ← before M26.5, turning the page right
    // and left since).
    QCOMPARE(keys(KeyContext::PreviewMode, KeyAction::NextImage), QStringLiteral("PgDown"));
    QCOMPARE(keys(KeyContext::PreviewMode, KeyAction::PreviousImage), QStringLiteral("PgUp"));
    QCOMPARE(keys(KeyContext::PreviewMode, KeyAction::LeaveMode), QStringLiteral("Esc"));
    QCOMPARE(keys(KeyContext::ReadingMode, KeyAction::PageDown), QStringLiteral("Space; PgDown"));
    QCOMPARE(keys(KeyContext::ReadingMode, KeyAction::PageUp), QStringLiteral("Shift+Space; PgUp"));
    QCOMPARE(keys(KeyContext::ReadingMode, KeyAction::LeaveMode), QStringLiteral("Esc"));
    // + and - alone in no mode: typed in the thumbnails' list, they go to
    // the names starting with them. Esc there is the search bar's and the
    // renaming's.
    for (const KeyContext context : EveryKeyContext()) {
        QVERIFY(!manager.GetAction(context, Keys("+")).has_value());
        QVERIFY(!manager.GetAction(context, Keys("-")).has_value());
    }
    QVERIFY(!manager.GetAllShortcuts(KeyContext::ThumbnailMode).contains(KeyAction::LeaveMode));
}

void TestKeyboardShortcutManager::defaults_performanceInformation_noKey()
{
    // R2-U90 (docs/milestones/M32-performance-settings.md, 待確認問題 4 的
    // (2)): a tool for finding what is slow, shown by F12 pressed by mistake
    // and kept on (its setting); no key by default, one can be given.
    QVERIFY(KeyboardShortcutManager::GetDefaultShortcuts(KeyContext::Global,
                                                         KeyAction::ToggleDebugOverlay)
                .isEmpty());
    KeyboardShortcutManager manager;
    QVERIFY(manager.GetShortcut(KeyContext::Global, KeyAction::ToggleDebugOverlay).isEmpty());
    QCOMPARE(manager.GetAction(KeyContext::Global, Keys("F12")), std::nullopt);
}

void TestKeyboardShortcutManager::defaults_groups_haveTheirActionsAndKeys()
{
    // M26.5 (docs/milestones/M26.5-shared-actions.md, 設計重點 1, 圖 1, 表
    // 1): zooming in and out and the folders beside global, the same in the
    // three modes; the animation's one group of the preview and the reading
    // mode; the other actions each mode's, as before. The file operations
    // and the bookmarks are global ones, apart only in the shortcuts tab.
    const KeyboardShortcutManager manager;
    const auto names = [](const QList<KeyAction>& actions) {  // sorted, to compare
        QStringList list;
        for (const KeyAction action : actions) {
            list << KeyActionName(action);
        }
        list.sort();
        return list;
    };
    const auto listed = [&manager, &names](KeyContext context) {
        QList<KeyAction> actions;
        for (const auto& [action, keys] : manager.GetAllShortcuts(context)) {
            actions << action;
        }
        return names(actions);
    };
    QCOMPARE(
        listed(KeyContext::Global),
        names({// 圖 1: the global ones
               KeyAction::OpenFile, KeyAction::OpenFolder, KeyAction::ToggleThumbnailMode,
               KeyAction::TogglePreviewMode, KeyAction::ToggleReadingMode, KeyAction::ZoomIn,
               KeyAction::ZoomOut, KeyAction::ToggleFullscreen, KeyAction::ToggleImmersiveMode,
               KeyAction::ToggleFolderTree, KeyAction::Refresh, KeyAction::GoBack,
               KeyAction::GoForward, KeyAction::GoUp, KeyAction::FocusLocation,
               KeyAction::NextFolder, KeyAction::PreviousFolder,
               KeyAction::AllReadingHistory,  // M30
               KeyAction::ShowImageInfo, KeyAction::ShowErrorList, KeyAction::ToggleDebugOverlay,
               KeyAction::Settings,
               KeyAction::UserGuide,  // M30-09
               KeyAction::Quit,
               // the file operations
               KeyAction::OpenExternally, KeyAction::ShowInExplorer, KeyAction::NewFolder,
               KeyAction::MoveToTrash, KeyAction::Rename, KeyAction::Undo, KeyAction::Redo,
               KeyAction::Cut, KeyAction::Copy, KeyAction::Paste, KeyAction::CopyImage,
               // the bookmarks
               KeyAction::ToggleBookmarksBar, KeyAction::AddBookmark, KeyAction::BookmarkManager}));
    QCOMPARE(listed(KeyContext::Animation),
             names({KeyAction::ToggleAnimation, KeyAction::NextFrame, KeyAction::PreviousFrame,
                    KeyAction::SpeedUpAnimation, KeyAction::SlowDownAnimation,
                    KeyAction::ResetAnimationSpeed, KeyAction::ToggleAnimationAutoplay,
                    KeyAction::ToggleAnimationLoop}));
    QCOMPARE(listed(KeyContext::ThumbnailMode),
             names({KeyAction::OpenSelected, KeyAction::SelectAll, KeyAction::Search,
                    KeyAction::ExpandAllGroups, KeyAction::CollapseAllGroups, KeyAction::SelectNext,
                    KeyAction::SelectPrevious, KeyAction::SelectUp, KeyAction::SelectDown}));
    QCOMPARE(listed(KeyContext::PreviewMode), names({KeyAction::TurnPageRight,
                                                     KeyAction::TurnPageLeft,
                                                     KeyAction::NextImage,
                                                     KeyAction::PreviousImage,
                                                     KeyAction::FirstImage,
                                                     KeyAction::LastImage,
                                                     KeyAction::GoToPage,
                                                     KeyAction::ScrollDown,
                                                     KeyAction::ScrollUp,
                                                     KeyAction::PageDown,
                                                     KeyAction::PageUp,
                                                     KeyAction::ZoomFit,
                                                     KeyAction::ZoomOriginal,
                                                     KeyAction::InputZoom,
                                                     KeyAction::SwitchDisplayMode,
                                                     KeyAction::ToggleDoublePage,
                                                     KeyAction::ToggleFirstPageSingle,
                                                     KeyAction::ToggleWidePageSingle,
                                                     KeyAction::ShiftPagePairing,
                                                     KeyAction::ShiftPagePairingAfter,
                                                     KeyAction::SwitchInterpolation,
                                                     KeyAction::RotateClockwise,
                                                     KeyAction::RotateCounterclockwise,
                                                     KeyAction::FlipHorizontally,
                                                     KeyAction::FlipVertically,
                                                     KeyAction::ToggleControlBars,
                                                     KeyAction::LeaveMode}));
    QCOMPARE(listed(KeyContext::ReadingMode),
             names({KeyAction::NextImage, KeyAction::PreviousImage, KeyAction::ScrollToTop,
                    KeyAction::ScrollToBottom, KeyAction::GoToPage, KeyAction::ScrollDown,
                    KeyAction::ScrollUp, KeyAction::PageDown, KeyAction::PageUp, KeyAction::ZoomFit,
                    KeyAction::ZoomOriginal, KeyAction::SwitchDisplayMode, KeyAction::InputZoom,
                    KeyAction::SwitchInterpolation, KeyAction::ToggleControlBars,
                    KeyAction::LeaveMode}));

    // The defaults of those moved and new (表 1): the thumbnail size's, the
    // folders' Alt+↓ and Alt+↑ (M26.5-02); the animation's as before; → and ← turning
    // the page right and left, PageDown and PageUp the next and the previous;
    // exiting by Alt+F4 too, first.
    const auto keys = [&manager](KeyContext context, KeyAction action) {
        return Text(manager.GetShortcuts(context, action));
    };
    QCOMPARE(keys(KeyContext::Global, KeyAction::ZoomIn), QStringLiteral("Ctrl+=; Ctrl++"));
    QCOMPARE(keys(KeyContext::Global, KeyAction::ZoomOut), QStringLiteral("Ctrl+-"));
    QCOMPARE(keys(KeyContext::Global, KeyAction::NextFolder), QStringLiteral("Alt+Down"));
    QCOMPARE(keys(KeyContext::Global, KeyAction::PreviousFolder), QStringLiteral("Alt+Up"));
    QCOMPARE(keys(KeyContext::Global, KeyAction::Quit), QStringLiteral("Alt+F4; Ctrl+Q"));
    QCOMPARE(keys(KeyContext::PreviewMode, KeyAction::TurnPageRight), QStringLiteral("Right"));
    QCOMPARE(keys(KeyContext::PreviewMode, KeyAction::TurnPageLeft), QStringLiteral("Left"));
    QCOMPARE(keys(KeyContext::PreviewMode, KeyAction::NextImage), QStringLiteral("PgDown"));
    QCOMPARE(keys(KeyContext::PreviewMode, KeyAction::PreviousImage), QStringLiteral("PgUp"));
    QCOMPARE(KeyActionName(KeyAction::TurnPageRight), QStringLiteral("turn_page_right"));
    QCOMPARE(KeyActionName(KeyAction::TurnPageLeft), QStringLiteral("turn_page_left"));
    QCOMPARE(keys(KeyContext::Animation, KeyAction::ToggleAnimation), QStringLiteral("P"));
    QCOMPARE(keys(KeyContext::Animation, KeyAction::NextFrame), QStringLiteral("."));
    QCOMPARE(keys(KeyContext::Animation, KeyAction::PreviousFrame), QStringLiteral(","));
    QCOMPARE(keys(KeyContext::Animation, KeyAction::SpeedUpAnimation), QStringLiteral("]"));
    QCOMPARE(keys(KeyContext::Animation, KeyAction::SlowDownAnimation), QStringLiteral("["));
    QCOMPARE(keys(KeyContext::Animation, KeyAction::ResetAnimationSpeed), QStringLiteral("\\"));
    QCOMPARE(keys(KeyContext::Animation, KeyAction::ToggleAnimationAutoplay), QString());
    QCOMPARE(keys(KeyContext::Animation, KeyAction::ToggleAnimationLoop), QString());
    QCOMPARE(KeyContextName(KeyContext::Animation), QStringLiteral("animation"));
    QCOMPARE(KeyContextFromName(QStringLiteral("animation")), std::optional(KeyContext::Animation));
}

void TestKeyboardShortcutManager::defaults_flip_hAndVInThePreviewModeOnly()
{
    // M27 (docs/milestones/M27-display-and-switching.md, 設計重點 6): H and
    // V mirror the page in the preview mode, conflicting with no other key;
    // the reading mode turns no pages, so mirrors none either.
    const KeyboardShortcutManager manager;
    QCOMPARE(Text(manager.GetShortcuts(KeyContext::PreviewMode, KeyAction::FlipHorizontally)),
             QStringLiteral("H"));
    QCOMPARE(Text(manager.GetShortcuts(KeyContext::PreviewMode, KeyAction::FlipVertically)),
             QStringLiteral("V"));
    QCOMPARE(KeyActionName(KeyAction::FlipHorizontally), QStringLiteral("flip_horizontally"));
    QCOMPARE(KeyActionName(KeyAction::FlipVertically), QStringLiteral("flip_vertically"));
    QCOMPARE(KeyActionFromName(QStringLiteral("flip_vertically")), KeyAction::FlipVertically);
    for (const KeyAction action : {KeyAction::FlipHorizontally, KeyAction::FlipVertically}) {
        for (const QKeySequence& key : manager.GetShortcuts(KeyContext::PreviewMode, action)) {
            QVERIFY(manager.GetConflicts(KeyContext::PreviewMode, key, action).isEmpty());
        }
        QVERIFY(!KeyboardShortcutManager::HasAction(KeyContext::ReadingMode, action));
        QCOMPARE(KeyboardShortcutManager::ContextOf(KeyContext::ReadingMode, action), std::nullopt);
    }
}

void TestKeyboardShortcutManager::defaults_newFolder_followsExplorer()
{
    // M10-03.
    const KeyboardShortcutManager manager;
    QCOMPARE(manager.GetShortcut(KeyContext::Global, KeyAction::NewFolder), Keys("Ctrl+Shift+N"));
    QCOMPARE(KeyActionName(KeyAction::NewFolder), QStringLiteral("new_folder"));
}

void TestKeyboardShortcutManager::defaults_everyContext_haveNoConflicts()
{
    // Each key of each action (M26): with no other action's; set again, as
    // the user would set them, none conflicting with another of the same
    // action and at most three. The animation's too (M26.5).
    KeyboardShortcutManager manager;
    for (const KeyContext context : EveryKeyContext()) {
        for (const auto& [action, sequences] : manager.GetAllShortcuts(context)) {
            for (const QKeySequence& sequence : sequences) {
                QVERIFY2(manager.GetConflicts(context, sequence, action).isEmpty(),
                         qPrintable(KeyActionName(action)));
            }
            QVERIFY2(manager.SetShortcuts(context, action, sequences),
                     qPrintable(KeyActionName(action)));
            // As the shortcuts have keys: Return for both Enter keys (M26-01).
            for (const QKeySequence& sequence : sequences) {
                QCOMPARE(KeyboardShortcutManager::Normalized(sequence), sequence);
            }
        }
    }
}

void TestKeyboardShortcutManager::defaults_fileManagement_followExplorer()
{
    // M6.5: Ctrl+C copies files, as in Explorer; copying the image moves
    // to Ctrl+Shift+C.
    const KeyboardShortcutManager manager;
    QCOMPARE(manager.GetShortcut(KeyContext::Global, KeyAction::Cut), Keys("Ctrl+X"));
    QCOMPARE(manager.GetShortcut(KeyContext::Global, KeyAction::Copy), Keys("Ctrl+C"));
    QCOMPARE(manager.GetShortcut(KeyContext::Global, KeyAction::Paste), Keys("Ctrl+V"));
    QCOMPARE(manager.GetShortcut(KeyContext::Global, KeyAction::Undo), Keys("Ctrl+Z"));
    // Redoing (docs/milestones/M29.5-tree-jump-redo.md, 設計重點 5): both
    // keys of the file managers and editors; Ctrl+Y first, the one menus
    // show, File Explorer's (R3-U32, M31.5).
    QCOMPARE(manager.GetShortcuts(KeyContext::Global, KeyAction::Redo),
             KeyList("Ctrl+Y; Ctrl+Shift+Z"));
    QCOMPARE(KeyActionName(KeyAction::Redo), QStringLiteral("redo"));
    QCOMPARE(manager.GetShortcut(KeyContext::Global, KeyAction::CopyImage), Keys("Ctrl+Shift+C"));
    QCOMPARE(KeyActionName(KeyAction::Cut), QStringLiteral("cut"));
    QCOMPARE(KeyActionName(KeyAction::Copy), QStringLiteral("copy"));
    QCOMPARE(KeyActionName(KeyAction::Paste), QStringLiteral("paste"));
    QCOMPARE(KeyActionName(KeyAction::Undo), QStringLiteral("undo"));
    QCOMPARE(KeyActionFromName(QStringLiteral("paste")), KeyAction::Paste);
}

void TestKeyboardShortcutManager::names_toAndFromText_roundTrip()
{
    QCOMPARE(KeyContextName(KeyContext::ThumbnailMode), QStringLiteral("thumbnail_mode"));
    QCOMPARE(KeyContextFromName(QStringLiteral("reading_mode")), KeyContext::ReadingMode);
    QCOMPARE(KeyActionName(KeyAction::ToggleFullscreen), QStringLiteral("toggle_fullscreen"));
    QCOMPARE(KeyActionFromName(QStringLiteral("toggle_control_bars")),
             KeyAction::ToggleControlBars);
    QCOMPARE(KeyActionFromName(QStringLiteral("go_up")), KeyAction::GoUp);
    QCOMPARE(KeyActionName(KeyAction::InputZoom), QStringLiteral("input_zoom"));
    QCOMPARE(KeyActionFromName(QStringLiteral("no_such_action")), std::nullopt);
    QCOMPARE(KeyContextFromName(QStringLiteral("Global")), std::nullopt);
}

void TestKeyboardShortcutManager::contextsIn_eachMode_haveEachActionOnce()
{
    // M26.5 (設計重點 1): in a mode its own actions work, the global ones,
    // and in the preview and the reading mode the animation's; an action is
    // in one of them, so that a mode has one set of keys for it.
    QCOMPARE(KeyboardShortcutManager::ContextsIn(KeyContext::PreviewMode),
             (QList{KeyContext::PreviewMode, KeyContext::Global, KeyContext::Animation}));
    QCOMPARE(KeyboardShortcutManager::ContextsIn(KeyContext::ReadingMode),
             (QList{KeyContext::ReadingMode, KeyContext::Global, KeyContext::Animation}));
    QCOMPARE(KeyboardShortcutManager::ContextsIn(KeyContext::ThumbnailMode),
             (QList{KeyContext::ThumbnailMode, KeyContext::Global}));
    QCOMPARE(KeyboardShortcutManager::ContextsIn(KeyContext::Animation),
             (QList{KeyContext::Animation, KeyContext::Global}));
    QCOMPARE(KeyboardShortcutManager::ContextsIn(KeyContext::Global), (QList{KeyContext::Global}));

    const KeyboardShortcutManager manager;
    for (const KeyContext mode :
         {KeyContext::PreviewMode, KeyContext::ThumbnailMode, KeyContext::ReadingMode}) {
        QStringList actions;
        for (const KeyContext context : KeyboardShortcutManager::ContextsIn(mode)) {
            for (const auto& [action, keys] : manager.GetAllShortcuts(context)) {
                QVERIFY2(!actions.contains(KeyActionName(action)),
                         qPrintable(KeyContextName(mode) + u' ' + KeyActionName(action)));
                actions << KeyActionName(action);
            }
        }
    }
}

void TestKeyboardShortcutManager::contextOf_anActionWhereAModeIs_isTheContextWithItsKeys()
{
    // M26.5: the views, the menus and the mouse ask by the mode; zooming and
    // the folders are global, the animation's of their group.
    using Manager = KeyboardShortcutManager;
    QCOMPARE(Manager::ContextOf(KeyContext::PreviewMode, KeyAction::NextImage),
             std::optional(KeyContext::PreviewMode));
    QCOMPARE(Manager::ContextOf(KeyContext::ReadingMode, KeyAction::NextImage),
             std::optional(KeyContext::ReadingMode));
    for (const KeyContext mode :
         {KeyContext::PreviewMode, KeyContext::ThumbnailMode, KeyContext::ReadingMode}) {
        for (const KeyAction action : {KeyAction::ZoomIn, KeyAction::ZoomOut, KeyAction::NextFolder,
                                       KeyAction::PreviousFolder}) {
            QCOMPARE(Manager::ContextOf(mode, action), std::optional(KeyContext::Global));
        }
        QCOMPARE(Manager::ContextOf(mode, KeyAction::Quit), std::optional(KeyContext::Global));
    }
    QCOMPARE(Manager::ContextOf(KeyContext::PreviewMode, KeyAction::ToggleAnimation),
             std::optional(KeyContext::Animation));
    QCOMPARE(Manager::ContextOf(KeyContext::ReadingMode, KeyAction::ToggleAnimationLoop),
             std::optional(KeyContext::Animation));
    // Not there: the thumbnail mode has no animation, the global context no
    // pages.
    QCOMPARE(Manager::ContextOf(KeyContext::ThumbnailMode, KeyAction::ToggleAnimation),
             std::nullopt);
    QCOMPARE(Manager::ContextOf(KeyContext::ThumbnailMode, KeyAction::NextImage), std::nullopt);
    QCOMPARE(Manager::ContextOf(KeyContext::ReadingMode, KeyAction::RotateClockwise), std::nullopt);
    QCOMPARE(Manager::ContextOf(KeyContext::Global, KeyAction::NextImage), std::nullopt);
    QCOMPARE(Manager::ContextOf(KeyContext::Global, KeyAction::ZoomIn),
             std::optional(KeyContext::Global));
}

void TestKeyboardShortcutManager::getConflicts_sameContext_isReported()
{
    const KeyboardShortcutManager manager;
    const QList<ShortcutConflict> conflicts =
        manager.GetConflicts(KeyContext::Global, Keys("Backspace"), KeyAction::Refresh);
    QCOMPARE(conflicts.size(), 1);
    QCOMPARE(conflicts[0].context, KeyContext::Global);
    QCOMPARE(conflicts[0].action, KeyAction::GoUp);
}

void TestKeyboardShortcutManager::getConflicts_modeAgainstGlobal_isReported()
{
    // Both shortcuts would work at once and Qt would trigger neither.
    const KeyboardShortcutManager manager;
    const QList<ShortcutConflict> mode_conflicts =
        manager.GetConflicts(KeyContext::PreviewMode, Keys("F5"), KeyAction::NextImage);
    QCOMPARE(mode_conflicts.size(), 1);
    QCOMPARE(mode_conflicts[0].context, KeyContext::Global);
    QCOMPARE(mode_conflicts[0].action, KeyAction::Refresh);

    // Space goes a screen on in the preview mode and in the reading mode.
    const QList<ShortcutConflict> global_conflicts =
        manager.GetConflicts(KeyContext::Global, Keys("Space"), KeyAction::Refresh);
    QCOMPARE(global_conflicts.size(), 2);
    QCOMPARE(global_conflicts[0].context, KeyContext::PreviewMode);
    QCOMPARE(global_conflicts[0].action, KeyAction::PageDown);
    QCOMPARE(global_conflicts[1].context, KeyContext::ReadingMode);
    QCOMPARE(global_conflicts[1].action, KeyAction::PageDown);
}

void TestKeyboardShortcutManager::getConflicts_betweenModes_isAllowed()
{
    // Preview and reading both use Ctrl+G to go to a page.
    const KeyboardShortcutManager manager;
    QVERIFY(manager.GetConflicts(KeyContext::PreviewMode, Keys("Ctrl+G"), KeyAction::GoToPage)
                .isEmpty());
    QVERIFY(manager.GetConflicts(KeyContext::ThumbnailMode, Keys("Home"), KeyAction::SelectAll)
                .isEmpty());
}

void TestKeyboardShortcutManager::getConflicts_animation_withThePreviewAndReadingModesOnly()
{
    // M26.5 (設計重點 1.7): the animation's keys work in the preview and the
    // reading mode, so not with theirs, nor with the global ones; the
    // thumbnail mode has no animation. Both ways.
    KeyboardShortcutManager manager;
    const QList<ShortcutConflict> preview =
        manager.GetConflicts(KeyContext::Animation, Keys("R"), KeyAction::ToggleAnimation);
    QCOMPARE(preview.size(), 1);
    QCOMPARE(preview[0].context, KeyContext::PreviewMode);
    QCOMPARE(preview[0].action, KeyAction::RotateClockwise);
    const QList<ShortcutConflict> both =
        manager.GetConflicts(KeyContext::Animation, Keys("Ctrl+G"), KeyAction::ToggleAnimation);
    QCOMPARE(both.size(), 2);
    QCOMPARE(both[0].context, KeyContext::PreviewMode);
    QCOMPARE(both[0].action, KeyAction::GoToPage);
    QCOMPARE(both[1].context, KeyContext::ReadingMode);
    QCOMPARE(both[1].action, KeyAction::GoToPage);
    const QList<ShortcutConflict> global =
        manager.GetConflicts(KeyContext::Animation, Keys("F5"), KeyAction::ToggleAnimation);
    QCOMPARE(global.size(), 1);
    QCOMPARE(global[0].context, KeyContext::Global);
    QCOMPARE(global[0].action, KeyAction::Refresh);
    // The thumbnail mode's Ctrl+A, Ctrl+F: free.
    QVERIFY(manager.GetConflicts(KeyContext::Animation, Keys("Ctrl+A")).isEmpty());
    QVERIFY(manager.SetShortcuts(KeyContext::Animation, KeyAction::ToggleAnimation,
                                 KeyList("P; Ctrl+F")));

    // The other way: P in the preview and the reading mode, not in the
    // thumbnail mode.
    for (const KeyContext mode : {KeyContext::PreviewMode, KeyContext::ReadingMode}) {
        const QList<ShortcutConflict> animation =
            manager.GetConflicts(mode, Keys("P"), KeyAction::GoToPage);
        QCOMPARE(animation.size(), 1);
        QCOMPARE(animation[0].context, KeyContext::Animation);
        QCOMPARE(animation[0].action, KeyAction::ToggleAnimation);
        QVERIFY(!manager.SetShortcuts(mode, KeyAction::GoToPage, {Keys("P")}));
    }
    QVERIFY(manager.GetConflicts(KeyContext::ThumbnailMode, Keys("P")).isEmpty());
    QVERIFY(manager.SetShortcuts(KeyContext::ThumbnailMode, KeyAction::SelectAll, {Keys("P")}));
}

void TestKeyboardShortcutManager::getConflicts_global_withEveryContext()
{
    // M26.5 (設計重點 1.7): a global key works in every mode, so with no
    // other action's; zooming and the folders, global, with the keys of the
    // three modes.
    KeyboardShortcutManager manager;
    const auto conflict_of = [&manager](KeyContext context, const char* key) {
        return manager.GetConflicts(context, Keys(key), KeyAction::ZoomIn);
    };
    const QList<ShortcutConflict> animation = conflict_of(KeyContext::Global, "P");
    QCOMPARE(animation.size(), 1);
    QCOMPARE(animation[0].context, KeyContext::Animation);
    const QList<ShortcutConflict> thumbnails = conflict_of(KeyContext::Global, "Ctrl+A");
    QCOMPARE(thumbnails.size(), 1);
    QCOMPARE(thumbnails[0].context, KeyContext::ThumbnailMode);
    QCOMPARE(thumbnails[0].action, KeyAction::SelectAll);
    const QList<ShortcutConflict> pages = conflict_of(KeyContext::Global, "Ctrl+G");
    QCOMPARE(pages.size(), 2);
    QCOMPARE(pages[0].context, KeyContext::PreviewMode);
    QCOMPARE(pages[1].context, KeyContext::ReadingMode);
    QVERIFY(!manager.SetShortcuts(KeyContext::Global, KeyAction::ZoomIn, {Keys("Ctrl+A")}));

    // Each mode's and the animation's keys with zooming's and the folders'.
    const QKeySequence next_folder = manager.GetShortcut(KeyContext::Global, KeyAction::NextFolder);
    QVERIFY(!next_folder.isEmpty());
    for (const KeyContext context : {KeyContext::PreviewMode, KeyContext::ThumbnailMode,
                                     KeyContext::ReadingMode, KeyContext::Animation}) {
        const QList<ShortcutConflict> zoom = manager.GetConflicts(context, Keys("Ctrl+="));
        QCOMPARE(zoom.size(), 1);
        QCOMPARE(zoom[0].context, KeyContext::Global);
        QCOMPARE(zoom[0].action, KeyAction::ZoomIn);
        const QList<ShortcutConflict> folder = manager.GetConflicts(context, next_folder);
        QCOMPARE(folder.size(), 1);
        QCOMPARE(folder[0].context, KeyContext::Global);
        QCOMPARE(folder[0].action, KeyAction::NextFolder);
    }
}

void TestKeyboardShortcutManager::getConflicts_emptySequence_hasNone()
{
    const KeyboardShortcutManager manager;
    QVERIFY(manager.GetConflicts(KeyContext::Global, QKeySequence()).isEmpty());
}

void TestKeyboardShortcutManager::getConflicts_chordStartingWithAnother_isReported()
{
    // Qt cannot tell Ctrl+O from the start of "Ctrl+O, Ctrl+E": neither works reliably.
    const KeyboardShortcutManager manager;
    const QList<ShortcutConflict> longer =
        manager.GetConflicts(KeyContext::Global, Keys("Ctrl+O, Ctrl+E"), KeyAction::OpenExternally);
    QCOMPARE(longer.size(), 1);
    QCOMPARE(longer[0].action, KeyAction::OpenFile);

    KeyboardShortcutManager changed;
    QVERIFY(changed.SetShortcuts(KeyContext::Global, KeyAction::OpenExternally,
                                 {Keys("Ctrl+K, Ctrl+E")}));
    const QList<ShortcutConflict> shorter =
        changed.GetConflicts(KeyContext::Global, Keys("Ctrl+K"), KeyAction::ShowImageInfo);
    QCOMPARE(shorter.size(), 1);
    QCOMPARE(shorter[0].action, KeyAction::OpenExternally);
    QVERIFY(changed.GetConflicts(KeyContext::Global, Keys("Ctrl+K, Ctrl+F")).isEmpty());
}

void TestKeyboardShortcutManager::overlaps_equalOrTheBeginning_only()
{
    // The rule of conflicts, also for the keys of one action (M26: the
    // shortcuts tab checks a key recorded against the action's others).
    const QKeySequence o = Keys("Ctrl+O");
    QVERIFY(KeyboardShortcutManager::Overlaps(o, o));
    QVERIFY(KeyboardShortcutManager::Overlaps(o, Keys("Ctrl+O, Ctrl+E")));
    QVERIFY(KeyboardShortcutManager::Overlaps(Keys("Ctrl+O, Ctrl+E"), o));
    QVERIFY(!KeyboardShortcutManager::Overlaps(o, Keys("Ctrl+E")));
    QVERIFY(!KeyboardShortcutManager::Overlaps(Keys("Ctrl+E, Ctrl+O"), o));  // not its beginning
    QVERIFY(!KeyboardShortcutManager::Overlaps(Keys("Ctrl+O, Ctrl+E"), Keys("Ctrl+O, Ctrl+F")));
    QVERIFY(!KeyboardShortcutManager::Overlaps(QKeySequence(), o));
    QVERIFY(!KeyboardShortcutManager::Overlaps(QKeySequence(), QKeySequence()));
}

void TestKeyboardShortcutManager::overlaps_theTwoEnterKeys_areOneKey()
{
    // M26-01 (the owner): in the shortcuts the keypad's Enter is the main
    // one, Return, also with the keypad named ("Num+"). Qt tells them apart.
    QVERIFY(KeyboardShortcutManager::Overlaps(Keys("Alt+Enter"), Keys("Alt+Return")));
    QVERIFY(KeyboardShortcutManager::Overlaps(Keys("Num+Enter"), Keys("Return")));
    QVERIFY(KeyboardShortcutManager::Overlaps(Keys("Ctrl+K, Enter"), Keys("Ctrl+K, Return")));
    QVERIFY(KeyboardShortcutManager::Overlaps(Keys("Enter"), Keys("Return, Ctrl+E")));
    QVERIFY(!KeyboardShortcutManager::Overlaps(Keys("Enter"), Keys("Alt+Return")));
    QCOMPARE(KeyboardShortcutManager::Normalized(Keys("Ctrl+Num+Enter, Enter")),
             Keys("Ctrl+Return, Return"));
    // The other keys of the keypad as they are.
    QCOMPARE(KeyboardShortcutManager::Normalized(Keys("Num++, Ctrl+K")), Keys("Num++, Ctrl+K"));
    QVERIFY(KeyboardShortcutManager::Normalized(QKeySequence()).isEmpty());
}

void TestKeyboardShortcutManager::getAction_keypadEnter_findsTheMainOnes()
{
    // M26-01: a key with the keypad's Enter is the one with the main Enter.
    const KeyboardShortcutManager manager;
    QCOMPARE(manager.GetAction(KeyContext::ThumbnailMode, Keys("Enter")),
             std::optional(KeyAction::OpenSelected));
    QCOMPARE(manager.GetAction(KeyContext::Global, Keys("Alt+Num+Enter")),
             std::optional(KeyAction::ToggleFullscreen));
    const QList<ShortcutConflict> conflicts =
        manager.GetConflicts(KeyContext::Global, Keys("Enter"));
    QCOMPARE(conflicts.size(), 1);
    QCOMPARE(conflicts[0].context, KeyContext::ThumbnailMode);
    QCOMPARE(conflicts[0].action, KeyAction::OpenSelected);
}

void TestKeyboardShortcutManager::getConflicts_everyKeyOfAnAction_isChecked()
{
    // M26 (設計重點 1.2): every key of an action, not only its first; a
    // mode's against the global ones both ways, the modes still sharing.
    KeyboardShortcutManager manager;
    QVERIFY(manager.SetShortcuts(KeyContext::Global, KeyAction::Refresh, KeyList("F5; F6")));
    QVERIFY(
        manager.SetShortcuts(KeyContext::PreviewMode, KeyAction::NextImage, KeyList("PgDown; F7")));

    const QList<ShortcutConflict> same =
        manager.GetConflicts(KeyContext::Global, Keys("F6"), KeyAction::GoUp);
    QCOMPARE(same.size(), 1);
    QCOMPARE(same[0].context, KeyContext::Global);
    QCOMPARE(same[0].action, KeyAction::Refresh);

    const QList<ShortcutConflict> global =
        manager.GetConflicts(KeyContext::PreviewMode, Keys("F6"), KeyAction::PreviousImage);
    QCOMPARE(global.size(), 1);
    QCOMPARE(global[0].context, KeyContext::Global);
    QCOMPARE(global[0].action, KeyAction::Refresh);

    const QList<ShortcutConflict> mode =
        manager.GetConflicts(KeyContext::Global, Keys("F7"), KeyAction::Refresh);
    QCOMPARE(mode.size(), 1);
    QCOMPARE(mode[0].context, KeyContext::PreviewMode);
    QCOMPARE(mode[0].action, KeyAction::NextImage);

    QVERIFY(
        manager.GetConflicts(KeyContext::ReadingMode, Keys("F7"), KeyAction::NextImage).isEmpty());
    // The action being changed is left out, with all its keys.
    QVERIFY(manager.GetConflicts(KeyContext::Global, Keys("F6"), KeyAction::Refresh).isEmpty());
}

void TestKeyboardShortcutManager::setShortcuts_conflict_isRefused()
{
    KeyboardShortcutManager manager;
    QVERIFY(!manager.SetShortcuts(KeyContext::Global, KeyAction::Refresh, {Keys("Backspace")}));
    // Any of the keys (M26).
    QVERIFY(
        !manager.SetShortcuts(KeyContext::Global, KeyAction::Refresh, KeyList("F6; Backspace")));
    QCOMPARE(Text(manager.GetShortcuts(KeyContext::Global, KeyAction::Refresh)),
             QStringLiteral("F5"));
}

void TestKeyboardShortcutManager::setShortcuts_actionNotInContext_isRefused()
{
    KeyboardShortcutManager manager;
    QVERIFY(!manager.SetShortcuts(KeyContext::ThumbnailMode, KeyAction::ZoomIn, {Keys("Ctrl+P")}));
    QVERIFY(manager.GetShortcuts(KeyContext::ThumbnailMode, KeyAction::ZoomIn).isEmpty());
    // Those of a mode moved (M26.5): set where they are now.
    QVERIFY(!manager.SetShortcuts(KeyContext::PreviewMode, KeyAction::ZoomIn, {Keys("Ctrl+P")}));
    QVERIFY(!manager.SetShortcuts(KeyContext::ReadingMode, KeyAction::ToggleAnimation,
                                  {Keys("Ctrl+P")}));
    QVERIFY(manager.GetShortcuts(KeyContext::PreviewMode, KeyAction::ZoomIn).isEmpty());
    QCOMPARE(Text(manager.GetShortcuts(KeyContext::Global, KeyAction::ZoomIn)),
             QStringLiteral("Ctrl+=; Ctrl++"));
    QCOMPARE(Text(manager.GetShortcuts(KeyContext::Animation, KeyAction::ToggleAnimation)),
             QStringLiteral("P"));
}

void TestKeyboardShortcutManager::setShortcuts_freeKeys_updateActionsAndSignal()
{
    KeyboardShortcutManager manager;
    QObject owner;
    QAction* action = manager.CreateAction(KeyContext::Global, KeyAction::GoUp, &owner);
    QSignalSpy changed(&manager, &KeyboardShortcutManager::ShortcutChanged);

    QVERIFY(manager.SetShortcuts(KeyContext::Global, KeyAction::GoUp, {Keys("Ctrl+Up")}));

    QCOMPARE(action->shortcut(), Keys("Ctrl+Up"));
    QCOMPARE(changed.count(), 1);
    QCOMPARE(changed[0][0].value<KeyContext>(), KeyContext::Global);
    QCOMPARE(changed[0][1].value<KeyAction>(), KeyAction::GoUp);

    // Two keys, three (M26, 設計重點 1.1): the action has them all, Qt
    // triggering it by each; the first is the one menus show. (Ctrl+Up and
    // Ctrl+Shift+Up: Alt+Up is the previous folder's since M26.5-02.)
    QVERIFY(manager.SetShortcuts(KeyContext::Global, KeyAction::GoUp,
                                 KeyList("Ctrl+Up; Ctrl+Shift+Up")));
    QCOMPARE(Text(action->shortcuts()), QStringLiteral("Ctrl+Up; Ctrl+Shift+Up"));
    QVERIFY(manager.SetShortcuts(KeyContext::Global, KeyAction::GoUp,
                                 KeyList("Ctrl+Shift+Up; Ctrl+Up; F9")));
    QCOMPARE(Text(action->shortcuts()), QStringLiteral("Ctrl+Shift+Up; Ctrl+Up; F9"));
    QCOMPARE(action->shortcut(), Keys("Ctrl+Shift+Up"));
    QCOMPARE(Text(manager.GetShortcuts(KeyContext::Global, KeyAction::GoUp)),
             QStringLiteral("Ctrl+Shift+Up; Ctrl+Up; F9"));
    QCOMPARE(manager.GetShortcut(KeyContext::Global, KeyAction::GoUp), Keys("Ctrl+Shift+Up"));
    QCOMPARE(changed.count(), 3);
    // The same keys again change nothing.
    QVERIFY(manager.SetShortcuts(KeyContext::Global, KeyAction::GoUp,
                                 KeyList("Ctrl+Shift+Up; Ctrl+Up; F9")));
    QCOMPARE(changed.count(), 3);
}

void TestKeyboardShortcutManager::setShortcuts_moreThanThree_isRefused()
{
    // M26, 待確認問題 4: three keys at most.
    KeyboardShortcutManager manager;
    QCOMPARE(KeyboardShortcutManager::kMaxShortcuts, 3);
    QVERIFY(
        !manager.SetShortcuts(KeyContext::Global, KeyAction::Refresh, KeyList("F5; F6; F7; F8")));
    QCOMPARE(Text(manager.GetShortcuts(KeyContext::Global, KeyAction::Refresh)),
             QStringLiteral("F5"));
}

void TestKeyboardShortcutManager::setShortcuts_keysConflictingWithEachOther_isRefused()
{
    // One key twice (Qt would trigger the action by neither), one starting as
    // another does, or an empty one.
    KeyboardShortcutManager manager;
    QVERIFY(!manager.SetShortcuts(KeyContext::Global, KeyAction::Refresh, KeyList("F6; F6")));
    QVERIFY(!manager.SetShortcuts(KeyContext::Global, KeyAction::Refresh,
                                  KeyList("Ctrl+K; Ctrl+K, Ctrl+E")));
    QVERIFY(!manager.SetShortcuts(KeyContext::Global, KeyAction::Refresh,
                                  {Keys("F6"), QKeySequence()}));
    QCOMPARE(Text(manager.GetShortcuts(KeyContext::Global, KeyAction::Refresh)),
             QStringLiteral("F5"));
}

void TestKeyboardShortcutManager::setShortcuts_none_removesTheKeys()
{
    KeyboardShortcutManager manager;
    QObject owner;
    QAction* action = manager.CreateAction(KeyContext::Global, KeyAction::Refresh, &owner);
    QVERIFY(manager.SetShortcuts(KeyContext::Global, KeyAction::Refresh, {}));
    QVERIFY(manager.GetShortcuts(KeyContext::Global, KeyAction::Refresh).isEmpty());
    QVERIFY(manager.GetShortcut(KeyContext::Global, KeyAction::Refresh).isEmpty());
    QVERIFY(action->shortcuts().isEmpty());
    // F5 is free again.
    QVERIFY(manager.GetConflicts(KeyContext::PreviewMode, Keys("F5")).isEmpty());
}

void TestKeyboardShortcutManager::setShortcuts_keypadEnter_isKeptAsTheMainOne()
{
    // M26-01: saved, listed and shown in the menus as Return; with Return,
    // one key twice. Taken off by either.
    KeyboardShortcutManager manager;
    QVERIFY(manager.SetShortcuts(KeyContext::Global, KeyAction::Refresh,
                                 KeyList("F5; Ctrl+Num+Enter")));
    QCOMPARE(Text(manager.GetShortcuts(KeyContext::Global, KeyAction::Refresh)),
             QStringLiteral("F5; Ctrl+Return"));
    QVERIFY(!manager.SetShortcuts(KeyContext::Global, KeyAction::Refresh,
                                  KeyList("Ctrl+Return; Ctrl+Enter")));
    manager.RemoveShortcut(KeyContext::Global, KeyAction::Refresh, Keys("Ctrl+Enter"));
    QCOMPARE(Text(manager.GetShortcuts(KeyContext::Global, KeyAction::Refresh)),
             QStringLiteral("F5"));
    // The thumbnail mode's opening has the main one, so the keypad's too.
    QVERIFY(!manager.SetShortcuts(KeyContext::Global, KeyAction::Refresh, KeyList("Enter")));
}

void TestKeyboardShortcutManager::removeShortcut_oneOfTheKeys_keepsTheOthers()
{
    // What Replace takes from another action (M26, 設計重點 6.3): the key, or
    // those starting as it does; that action keeps its other keys.
    KeyboardShortcutManager manager;
    QObject owner;
    QAction* action = manager.CreateAction(KeyContext::Global, KeyAction::Refresh, &owner);
    QVERIFY(manager.SetShortcuts(KeyContext::Global, KeyAction::Refresh,
                                 KeyList("Ctrl+K, Ctrl+E; F5; Ctrl+K, Ctrl+F")));
    manager.RemoveShortcut(KeyContext::Global, KeyAction::Refresh, Keys("F9"));
    QCOMPARE(Text(manager.GetShortcuts(KeyContext::Global, KeyAction::Refresh)),
             QStringLiteral("Ctrl+K, Ctrl+E; F5; Ctrl+K, Ctrl+F"));
    manager.RemoveShortcut(KeyContext::Global, KeyAction::Refresh, Keys("Ctrl+K"));
    QCOMPARE(Text(manager.GetShortcuts(KeyContext::Global, KeyAction::Refresh)),
             QStringLiteral("F5"));
    QCOMPARE(Text(action->shortcuts()), QStringLiteral("F5"));
    manager.RemoveShortcut(KeyContext::Global, KeyAction::Refresh, Keys("F5"));
    QVERIFY(manager.GetShortcuts(KeyContext::Global, KeyAction::Refresh).isEmpty());
    QVERIFY(action->shortcuts().isEmpty());
}

void TestKeyboardShortcutManager::createAction_globalAndMode_setsShortcutContextAndName()
{
    KeyboardShortcutManager manager;
    QObject owner;
    QAction* global = manager.CreateAction(KeyContext::Global, KeyAction::Quit, &owner);
    QCOMPARE(global->parent(), &owner);
    QCOMPARE(global->shortcut(), Keys("Alt+F4"));  // its first (M26.5)
    QCOMPARE(global->shortcutContext(), Qt::WindowShortcut);
    QCOMPARE(global->objectName(), QStringLiteral("action_global_quit"));

    QAction* mode = manager.CreateAction(KeyContext::ThumbnailMode, KeyAction::SelectAll, &owner);
    QCOMPARE(mode->shortcutContext(), Qt::WidgetWithChildrenShortcut);
    QCOMPARE(mode->objectName(), QStringLiteral("action_thumbnail_mode_select_all"));

    // Made with every key the action has (M26).
    QVERIFY(manager.SetShortcuts(KeyContext::Global, KeyAction::Refresh, KeyList("F5; F6")));
    QAction* refresh = manager.CreateAction(KeyContext::Global, KeyAction::Refresh, &owner);
    QCOMPARE(Text(refresh->shortcuts()), QStringLiteral("F5; F6"));

    // An action deleted with its owner is no longer updated.
    delete global;
    QVERIFY(manager.SetShortcuts(KeyContext::Global, KeyAction::Quit, {Keys("Ctrl+W")}));
}

void TestKeyboardShortcutManager::createAction_sharedActionInAMode_hasItsKeysInTheView()
{
    // M26.5 (設計重點 1.8): each view has its own action for zooming, the
    // folders and the animation, as before, working only there; its keys
    // are the global ones or the animation's, set once for every view.
    KeyboardShortcutManager manager;
    QObject owner;
    QAction* preview = manager.CreateAction(KeyContext::PreviewMode, KeyAction::ZoomIn, &owner);
    QAction* thumbnails =
        manager.CreateAction(KeyContext::ThumbnailMode, KeyAction::ZoomIn, &owner);
    QAction* reading = manager.CreateAction(KeyContext::ReadingMode, KeyAction::ZoomIn, &owner);
    for (const QAction* action : {preview, thumbnails, reading}) {
        QCOMPARE(Text(action->shortcuts()), QStringLiteral("Ctrl+=; Ctrl++"));
        QCOMPARE(action->shortcutContext(), Qt::WidgetWithChildrenShortcut);
    }
    QCOMPARE(preview->objectName(), QStringLiteral("action_preview_mode_zoom_in"));
    QCOMPARE(thumbnails->objectName(), QStringLiteral("action_thumbnail_mode_zoom_in"));
    QAction* play =
        manager.CreateAction(KeyContext::ReadingMode, KeyAction::ToggleAnimation, &owner);
    QCOMPARE(play->shortcut(), Keys("P"));
    QCOMPARE(play->shortcutContext(), Qt::WidgetWithChildrenShortcut);
    QCOMPARE(play->objectName(), QStringLiteral("action_reading_mode_toggle_animation"));

    // Changed once, each view's follows; the signal says where they are.
    QSignalSpy changed(&manager, &KeyboardShortcutManager::ShortcutChanged);
    QVERIFY(manager.SetShortcuts(KeyContext::Global, KeyAction::ZoomIn, KeyList("Z; Ctrl+=")));
    for (const QAction* action : {preview, thumbnails, reading}) {
        QCOMPARE(Text(action->shortcuts()), QStringLiteral("Z; Ctrl+="));
    }
    QVERIFY(manager.SetShortcuts(KeyContext::Animation, KeyAction::ToggleAnimation, {Keys("O")}));
    QCOMPARE(play->shortcut(), Keys("O"));
    QCOMPARE(changed.count(), 2);
    QCOMPARE(changed[0][0].value<KeyContext>(), KeyContext::Global);
    QCOMPARE(changed[0][1].value<KeyAction>(), KeyAction::ZoomIn);
    QCOMPARE(changed[1][0].value<KeyContext>(), KeyContext::Animation);
    QCOMPARE(changed[1][1].value<KeyAction>(), KeyAction::ToggleAnimation);
    manager.ResetToDefaults();
    QCOMPARE(Text(reading->shortcuts()), QStringLiteral("Ctrl+=; Ctrl++"));
    QCOMPARE(play->shortcut(), Keys("P"));
}

void TestKeyboardShortcutManager::createAction_mainEnter_alsoTakesTheKeypads()
{
    // M26-01: Qt tells the two apart, so the action has the keypad's too,
    // after its keys (the first is the one menus show); each Return of a
    // chord either of them. "Enter" is the keypad's, as Qt looks again
    // without the keypad.
    KeyboardShortcutManager manager;
    const QAction* full_screen =
        manager.CreateAction(KeyContext::Global, KeyAction::ToggleFullscreen, &manager);
    QCOMPARE(Text(full_screen->shortcuts()), QStringLiteral("F11; Alt+Return; Alt+Enter"));
    const QAction* refresh = manager.CreateAction(KeyContext::Global, KeyAction::Refresh, &manager);
    QVERIFY(manager.SetShortcuts(KeyContext::Global, KeyAction::Refresh,
                                 KeyList("Ctrl+K, Return, Return; F5")));
    QCOMPARE(Text(refresh->shortcuts()),
             QStringLiteral("Ctrl+K, Return, Return; F5; Ctrl+K, Enter, Return; "
                            "Ctrl+K, Return, Enter; Ctrl+K, Enter, Enter"));
    QCOMPARE(Text(manager.GetShortcuts(KeyContext::Global, KeyAction::Refresh)),
             QStringLiteral("Ctrl+K, Return, Return; F5"));
}

void TestKeyboardShortcutManager::getAction_anyOfTheKeys_findsTheAction()
{
    KeyboardShortcutManager manager;
    QCOMPARE(manager.GetAction(KeyContext::Global, Keys("F5")), std::optional(KeyAction::Refresh));
    QCOMPARE(manager.GetAction(KeyContext::Global, Keys("Ctrl+F12")), std::nullopt);
    QVERIFY(manager.SetShortcuts(KeyContext::Global, KeyAction::Refresh, KeyList("F5; Ctrl+F12")));
    QCOMPARE(manager.GetAction(KeyContext::Global, Keys("Ctrl+F12")),
             std::optional(KeyAction::Refresh));
}

void TestKeyboardShortcutManager::loadFromSettings_override_isApplied()
{
    KeyboardShortcutManager manager;
    const QStringList warnings =
        manager.LoadFromSettings(Json(R"({"global": {"go_up": "Ctrl+Up"}})"));
    QVERIFY2(warnings.isEmpty(), qPrintable(warnings.join(u'\n')));
    QCOMPARE(manager.GetShortcut(KeyContext::Global, KeyAction::GoUp), Keys("Ctrl+Up"));
    QCOMPARE(manager.GetShortcut(KeyContext::Global, KeyAction::Refresh), Keys("F5"));
}

void TestKeyboardShortcutManager::loadFromSettings_emptyString_removesShortcut()
{
    KeyboardShortcutManager manager;
    const QStringList warnings =
        manager.LoadFromSettings(Json(R"({"global": {"move_to_trash": ""}})"));
    QVERIFY(warnings.isEmpty());
    QVERIFY(manager.GetShortcut(KeyContext::Global, KeyAction::MoveToTrash).isEmpty());
}

void TestKeyboardShortcutManager::loadFromSettings_invalidSequence_keepsDefault()
{
    KeyboardShortcutManager manager;
    const QStringList warnings =
        manager.LoadFromSettings(Json(R"({"global": {"go_up": "Ctrl+Nope"}})"));
    QCOMPARE(warnings.size(), 1);
    QVERIFY2(warnings[0].contains(QStringLiteral("keyboard_shortcuts.global.go_up")),
             qPrintable(warnings[0]));
    QCOMPARE(manager.GetShortcut(KeyContext::Global, KeyAction::GoUp), Keys("Backspace"));
}

void TestKeyboardShortcutManager::loadFromSettings_unknownNames_areReported()
{
    KeyboardShortcutManager manager;
    const QStringList warnings = manager.LoadFromSettings(Json(
        R"({"globl": {"go_up": "Ctrl+Up"}, "thumbnail_mode": {"zoom_in": "Ctrl+P", "fly": "F"}})"));
    QCOMPARE(warnings.size(), 3);
    const QString text = warnings.join(u'\n');
    QVERIFY2(text.contains(QStringLiteral("keyboard_shortcuts.globl")), qPrintable(text));
    QVERIFY2(text.contains(QStringLiteral("keyboard_shortcuts.thumbnail_mode.zoom_in")),
             qPrintable(text));
    QVERIFY2(text.contains(QStringLiteral("keyboard_shortcuts.thumbnail_mode.fly")),
             qPrintable(text));
    QCOMPARE(manager.GetShortcut(KeyContext::Global, KeyAction::GoUp), Keys("Backspace"));
}

void TestKeyboardShortcutManager::load_arrayOfAThousandKeys_readsTheFirstOnes()
{
    // CS-05 (M31.5): each key of an action's array was compared with all
    // those before it, the ones left out too, and each gave an issue: a file
    // with a long array (16 MiB allowed) froze the window. Only the first
    // kMaxKeysRead are read, the others counted as left out with them.
    QJsonArray keys;
    for (int i = 0; i < 1000; ++i) {
        keys.append(i % 2 == 0 ? QStringLiteral("not a key %1").arg(i)
                               : QStringLiteral("Ctrl+Alt+F%1").arg(1 + i % 12));
    }
    KeyboardShortcutManager manager;
    const QList<ShortcutLoadIssue> issues = manager.Load(
        QJsonObject{{QStringLiteral("version"), KeyboardShortcutManager::kVersion},
                    {QStringLiteral("global"), QJsonObject{{QStringLiteral("refresh"), keys}}}});
    QVERIFY2(issues.size() <= KeyboardShortcutManager::kMaxKeysRead + 1,
             qPrintable(QString::number(issues.size())));
    QCOMPARE(manager.GetShortcuts(KeyContext::Global, KeyAction::Refresh),
             QList<QKeySequence>({Keys("Ctrl+Alt+F2"), Keys("Ctrl+Alt+F4"), Keys("Ctrl+Alt+F6")}));
    const auto too_many =
        std::find_if(issues.begin(), issues.end(), [](const ShortcutLoadIssue& issue) {
            return issue.kind == ShortcutLoadIssue::Kind::TooManyKeys;
        });
    QVERIFY(too_many != issues.end());
    QCOMPARE(too_many->more, 1000 - KeyboardShortcutManager::kMaxKeysRead);
}

void TestKeyboardShortcutManager::load_thousandsOfUnknownActions_listsAThousand()
{
    // CS-05 (M31.5): a file of thousands of names (16 MiB allowed: millions)
    // gave as many issues, each a line of the log and of what an import says.
    // The first kMaxIssues are listed, the others counted in the last one.
    QJsonObject actions;
    for (int i = 0; i < 5000; ++i) {
        actions[QStringLiteral("no_such_action_%1").arg(i)] = QStringLiteral("F1");
    }
    KeyboardShortcutManager manager;
    const QList<ShortcutLoadIssue> issues =
        manager.Load(QJsonObject{{QStringLiteral("version"), KeyboardShortcutManager::kVersion},
                                 {QStringLiteral("global"), actions}});
    QCOMPARE(issues.size(), KeyboardShortcutManager::kMaxIssues + 1);
    QCOMPARE(issues.last().kind, ShortcutLoadIssue::Kind::MoreIssues);
    QCOMPARE(issues.last().more, 5000 - KeyboardShortcutManager::kMaxIssues);
}

void TestKeyboardShortcutManager::loadFromSettings_wrongTypes_areReported()
{
    KeyboardShortcutManager manager;
    const QStringList warnings =
        manager.LoadFromSettings(Json(R"({"global": {"go_up": 5}, "preview_mode": "Right"})"));
    QCOMPARE(warnings.size(), 2);
    QCOMPARE(manager.GetShortcut(KeyContext::Global, KeyAction::GoUp), Keys("Backspace"));
}

void TestKeyboardShortcutManager::
    loadFromSettings_conflictWithADefault_keepsTheUsersAndTheDefaultGoes()
{
    // A key the user chose that an action not changed has by default (a
    // newer version gave it to that action, or the file was edited): the
    // user's stays, that action has none and keeps having none (M15, 待處理
    // 清單 M9.5-R3; the user's went back to its default before). F5 would
    // work as both "refresh" (global) and "next image" (preview).
    KeyboardShortcutManager manager;
    QStringList warnings =
        manager.LoadFromSettings(Json(R"({"preview_mode": {"next_image": "F5"}})"));
    QCOMPARE(warnings.size(), 1);
    QVERIFY2(warnings[0].contains(QStringLiteral("keyboard_shortcuts.global.refresh")) &&
                 warnings[0].contains(QStringLiteral("keyboard_shortcuts.preview_mode.next_image")),
             qPrintable(warnings[0]));
    QCOMPARE(manager.GetShortcut(KeyContext::PreviewMode, KeyAction::NextImage), Keys("F5"));
    QVERIFY(manager.GetShortcut(KeyContext::Global, KeyAction::Refresh).isEmpty());
    QCOMPARE(manager.SaveToSettings().value(QStringLiteral("global")).toObject(),
             Json(R"({"refresh": ""})"));

    // C, the preview mode's "cover alone", for a global action.
    warnings = manager.LoadFromSettings(Json(R"({"global": {"refresh": "C"}})"));
    QCOMPARE(warnings.size(), 1);
    QCOMPARE(manager.GetShortcut(KeyContext::Global, KeyAction::Refresh), Keys("C"));
    QVERIFY(
        manager.GetShortcut(KeyContext::PreviewMode, KeyAction::ToggleFirstPageSingle).isEmpty());
    QCOMPARE(manager.GetShortcut(KeyContext::PreviewMode, KeyAction::NextImage), Keys("PgDown"));
}

void TestKeyboardShortcutManager::loadFromSettings_conflictBetweenChanges_oneKeepsItsDefault()
{
    // Two changes with the same key (the file edited by hand): one of them
    // goes back to its default, as before.
    KeyboardShortcutManager manager;
    const QStringList warnings =
        manager.LoadFromSettings(Json(R"({"global": {"go_up": "F9", "refresh": "F9"}})"));
    QCOMPARE(warnings.size(), 1);
    const bool up_kept = manager.GetShortcut(KeyContext::Global, KeyAction::GoUp) == Keys("F9");
    const bool refresh_kept =
        manager.GetShortcut(KeyContext::Global, KeyAction::Refresh) == Keys("F9");
    QVERIFY(up_kept != refresh_kept);
    QCOMPARE(
        manager.GetShortcut(KeyContext::Global, up_kept ? KeyAction::Refresh : KeyAction::GoUp),
        up_kept ? Keys("F5") : Keys("Backspace"));
}

void TestKeyboardShortcutManager::
    load_changeBackToItsDefaultThenWanted_bothChangesSoOneKeepsItsDefault()
{
    // "Up" goes back to its default (its F9 is the refresh's, a change too);
    // the previous image's change wants that default. Both changed by the
    // user: one keeps its default, as two changes do (M15, 實作時的決定 3).
    // "Up" was taken for one not changed, and lost its key altogether.
    // This version's settings (M26.5: with its version).
    KeyboardShortcutManager manager;
    const QList<ShortcutLoadIssue> issues =
        manager.Load(Json(R"({"version": 3, "global": {"go_up": "F9", "refresh": "F9"},)"
                          R"( "preview_mode": {"previous_image": "Backspace"}})"));
    QCOMPARE(manager.GetShortcut(KeyContext::Global, KeyAction::GoUp), Keys("Backspace"));
    QCOMPARE(manager.GetShortcut(KeyContext::Global, KeyAction::Refresh), Keys("F9"));
    QCOMPARE(manager.GetShortcut(KeyContext::PreviewMode, KeyAction::PreviousImage), Keys("PgUp"));
    QCOMPARE(issues.size(), 2);
    for (const ShortcutLoadIssue& issue : issues) {
        QCOMPARE(issue.kind, ShortcutLoadIssue::Kind::Conflict);
    }
    QCOMPARE(issues[1].name, QStringLiteral("preview_mode.previous_image"));
    QCOMPARE(issues[1].other_action, KeyAction::GoUp);
}

void TestKeyboardShortcutManager::load_conflictWithAChangeAndADefault_namesTheChange()
{
    // Ctrl+I for both the cut and the undo, and the image information's
    // default: the cut keeps its default because of the undo, a change too,
    // which then takes the key from the image information.
    KeyboardShortcutManager manager;
    const QList<ShortcutLoadIssue> issues =
        manager.Load(Json(R"({"global": {"cut": "Ctrl+I", "undo": "Ctrl+I"}})"));
    QCOMPARE(manager.GetShortcut(KeyContext::Global, KeyAction::Cut), Keys("Ctrl+X"));
    QCOMPARE(manager.GetShortcut(KeyContext::Global, KeyAction::Undo), Keys("Ctrl+I"));
    QVERIFY(manager.GetShortcut(KeyContext::Global, KeyAction::ShowImageInfo).isEmpty());
    QCOMPARE(issues.size(), 2);
    QCOMPARE(issues[0].kind, ShortcutLoadIssue::Kind::Conflict);
    QCOMPARE(issues[0].action, KeyAction::Cut);
    QCOMPARE(issues[0].other_action, KeyAction::Undo);
    QCOMPARE(issues[1].kind, ShortcutLoadIssue::Kind::DefaultTaken);
    QCOMPARE(issues[1].action, KeyAction::ShowImageInfo);
    QCOMPARE(issues[1].other_action, KeyAction::Undo);
}

void TestKeyboardShortcutManager::loadFromSettings_swap_isApplied()
{
    // Each one alone would conflict with the other's default; together they do not.
    KeyboardShortcutManager manager;
    const QStringList warnings =
        manager.LoadFromSettings(Json(R"({"global": {"go_up": "F5", "refresh": "Backspace"}})"));
    QVERIFY2(warnings.isEmpty(), qPrintable(warnings.join(u'\n')));
    QCOMPARE(manager.GetShortcut(KeyContext::Global, KeyAction::GoUp), Keys("F5"));
    QCOMPARE(manager.GetShortcut(KeyContext::Global, KeyAction::Refresh), Keys("Backspace"));
}

void TestKeyboardShortcutManager::load_array_givesTheKeysInOrder()
{
    // Two keys or more (M26, 設計重點 1.4): an array, in order.
    KeyboardShortcutManager manager;
    const QList<ShortcutLoadIssue> issues =
        manager.Load(Json(R"({"global": {"refresh": ["F6", "F5", "Ctrl+R"]}})"));
    QVERIFY(issues.isEmpty());
    QCOMPARE(Text(manager.GetShortcuts(KeyContext::Global, KeyAction::Refresh)),
             QStringLiteral("F6; F5; Ctrl+R"));
}

void TestKeyboardShortcutManager::load_emptyArray_removesTheKeys()
{
    // As an empty string.
    KeyboardShortcutManager manager;
    QVERIFY(manager.Load(Json(R"({"global": {"refresh": []}})")).isEmpty());
    QVERIFY(manager.GetShortcuts(KeyContext::Global, KeyAction::Refresh).isEmpty());
}

void TestKeyboardShortcutManager::load_arrayEntriesNotKeys_areLeftOut()
{
    // The other keys stay (設計重點 1.4): an entry that is not a key
    // sequence, not a string (as JSON), or empty, is left out.
    KeyboardShortcutManager manager;
    const QList<ShortcutLoadIssue> issues =
        manager.Load(Json(R"({"global": {"refresh": ["F6", "Ctrl+Nope", 5, "", "F7"]}})"));
    QCOMPARE(Text(manager.GetShortcuts(KeyContext::Global, KeyAction::Refresh)),
             QStringLiteral("F6; F7"));
    QCOMPARE(issues.size(), 3);
    for (const ShortcutLoadIssue& issue : issues) {
        QCOMPARE(issue.kind, ShortcutLoadIssue::Kind::NotAKeySequence);
        QCOMPARE(issue.name, QStringLiteral("global.refresh"));
    }
    QCOMPARE(issues[0].value, QStringLiteral("Ctrl+Nope"));
    QCOMPARE(issues[1].value, QStringLiteral("5"));
    QCOMPARE(issues[2].value, QString());
}

void TestKeyboardShortcutManager::load_arrayOfNoKeys_keepsTheDefault()
{
    // Nothing written there can be used: as a string that is not a key.
    KeyboardShortcutManager manager;
    const QStringList warnings =
        manager.LoadFromSettings(Json(R"({"global": {"refresh": ["Ctrl+Nope"]}})"));
    QCOMPARE(warnings.size(), 1);
    QVERIFY2(warnings[0].contains(QStringLiteral("keyboard_shortcuts.global.refresh")),
             qPrintable(warnings[0]));
    QCOMPARE(Text(manager.GetShortcuts(KeyContext::Global, KeyAction::Refresh)),
             QStringLiteral("F5"));
    QVERIFY(manager.SaveToSettings().isEmpty());
}

void TestKeyboardShortcutManager::load_arrayRepeatingAKey_leavesTheRepeatOut()
{
    // A key twice, or one starting as an earlier one does (the file edited
    // by hand): Qt would not trigger the action by it (設計重點 1.2).
    KeyboardShortcutManager manager;
    const QList<ShortcutLoadIssue> issues =
        manager.Load(Json(R"({"global": {"refresh": ["F6", "Ctrl+K", "F6", "Ctrl+K, Ctrl+E"]}})"));
    QCOMPARE(Text(manager.GetShortcuts(KeyContext::Global, KeyAction::Refresh)),
             QStringLiteral("F6; Ctrl+K"));
    QCOMPARE(issues.size(), 2);
    QCOMPARE(issues[0].kind, ShortcutLoadIssue::Kind::Repeated);
    QCOMPARE(issues[0].name, QStringLiteral("global.refresh"));
    QCOMPARE(issues[0].value, QStringLiteral("F6"));
    QCOMPARE(issues[1].kind, ShortcutLoadIssue::Kind::Repeated);
    QCOMPARE(issues[1].value, QStringLiteral("Ctrl+K, Ctrl+E"));
    const QString text = KeyboardShortcutManager::Describe(issues[1]);
    QVERIFY2(text.contains(QStringLiteral("keyboard_shortcuts.global.refresh")) &&
                 text.contains(QStringLiteral("Ctrl+K, Ctrl+E")),
             qPrintable(text));
}

void TestKeyboardShortcutManager::load_arrayOfMoreThanThree_keepsTheFirstThree()
{
    // 待確認問題 4: the first three keys; what is not a key does not count.
    KeyboardShortcutManager manager;
    const QList<ShortcutLoadIssue> issues = manager.Load(
        Json(R"({"global": {"refresh": ["F6", "F7", "Ctrl+Nope", "F8", "F9", "F10"]}})"));
    QCOMPARE(Text(manager.GetShortcuts(KeyContext::Global, KeyAction::Refresh)),
             QStringLiteral("F6; F7; F8"));
    QCOMPARE(issues.size(), 2);
    QCOMPARE(issues[0].kind, ShortcutLoadIssue::Kind::NotAKeySequence);
    QCOMPARE(issues[1].kind, ShortcutLoadIssue::Kind::TooManyKeys);
    QCOMPARE(issues[1].name, QStringLiteral("global.refresh"));
    QCOMPARE(issues[1].value, QStringLiteral("F9; F10"));
    const QString text = KeyboardShortcutManager::Describe(issues[1]);
    QVERIFY2(text.contains(QStringLiteral("keyboard_shortcuts.global.refresh")) &&
                 text.contains(QStringLiteral("F9; F10")),
             qPrintable(text));
}

void TestKeyboardShortcutManager::load_changeWithSeveralKeys_takesEachDefaultItHas()
{
    // Each key of a change (設計重點 1.3): an action not changed whose default
    // it has loses it, the change keeping all its keys.
    KeyboardShortcutManager manager;
    const QList<ShortcutLoadIssue> issues =
        manager.Load(Json(R"({"global": {"refresh": ["Backspace", "F5", "F2"]}})"));
    QCOMPARE(Text(manager.GetShortcuts(KeyContext::Global, KeyAction::Refresh)),
             QStringLiteral("Backspace; F5; F2"));
    QVERIFY(manager.GetShortcuts(KeyContext::Global, KeyAction::GoUp).isEmpty());
    QVERIFY(manager.GetShortcuts(KeyContext::Global, KeyAction::Rename).isEmpty());
    QCOMPARE(issues.size(), 2);
    QCOMPARE(issues[0].kind, ShortcutLoadIssue::Kind::DefaultTaken);
    QCOMPARE(issues[0].action, KeyAction::GoUp);
    QCOMPARE(issues[0].value, QStringLiteral("Backspace"));
    QCOMPARE(issues[0].other_action, KeyAction::Refresh);
    QCOMPARE(issues[1].kind, ShortcutLoadIssue::Kind::DefaultTaken);
    QCOMPARE(issues[1].action, KeyAction::Rename);
    QCOMPARE(issues[1].value, QStringLiteral("F2"));
}

void TestKeyboardShortcutManager::load_changesSharingOneKey_oneKeepsAllItsDefaults()
{
    // Two changes sharing one of their keys (the file edited by hand): one
    // goes back to its defaults, all of them, as one key did (M26).
    KeyboardShortcutManager manager;
    const QList<ShortcutLoadIssue> issues =
        manager.Load(Json(R"({"global": {"go_up": ["F9", "F10"], "refresh": "F10"}})"));
    QCOMPARE(issues.size(), 1);
    QCOMPARE(issues[0].kind, ShortcutLoadIssue::Kind::Conflict);
    QCOMPARE(issues[0].value, QStringLiteral("F10"));
    const QString up = Text(manager.GetShortcuts(KeyContext::Global, KeyAction::GoUp));
    const QString refresh = Text(manager.GetShortcuts(KeyContext::Global, KeyAction::Refresh));
    QVERIFY2((up == QStringLiteral("F9; F10") && refresh == QStringLiteral("F5")) ||
                 (up == QStringLiteral("Backspace") && refresh == QStringLiteral("F10")),
             qPrintable(up + QStringLiteral(" | ") + refresh));
}

void TestKeyboardShortcutManager::load_issues_sayWhatWasLeftOutAndWhy()
{
    // M15: what an import tells the user, from what was left out or changed
    // (the log says it in English, as before: LoadFromSettings()). In the
    // order of the object, whose names are sorted.
    KeyboardShortcutManager manager;
    const QList<ShortcutLoadIssue> issues = manager.Load(Json(
        R"({"globl": {}, "global": {"fly": "F", "go_up": 5, "quit": "Ctrl+Nope", "refresh": "C"},)"
        R"( "preview_mode": "Right"})"));
    QCOMPARE(issues.size(), 6);
    QCOMPARE(issues[0].kind, ShortcutLoadIssue::Kind::UnknownAction);
    QCOMPARE(issues[0].name, QStringLiteral("global.fly"));
    QCOMPARE(issues[1].kind, ShortcutLoadIssue::Kind::NotAStringOrArray);
    QCOMPARE(issues[1].name, QStringLiteral("global.go_up"));
    QCOMPARE(issues[2].kind, ShortcutLoadIssue::Kind::NotAKeySequence);
    QCOMPARE(issues[2].name, QStringLiteral("global.quit"));
    QCOMPARE(issues[2].value, QStringLiteral("Ctrl+Nope"));
    QCOMPARE(issues[3].kind, ShortcutLoadIssue::Kind::UnknownContext);
    QCOMPARE(issues[3].name, QStringLiteral("globl"));
    QCOMPARE(issues[4].kind, ShortcutLoadIssue::Kind::NotAnObject);
    QCOMPARE(issues[4].name, QStringLiteral("preview_mode"));
    // C was the preview mode's "cover alone" (M9.5-R3).
    QCOMPARE(issues[5].kind, ShortcutLoadIssue::Kind::DefaultTaken);
    QCOMPARE(issues[5].name, QStringLiteral("preview_mode.toggle_first_page_single"));
    QCOMPARE(issues[5].value, QStringLiteral("C"));
    QCOMPARE(issues[5].context, KeyContext::PreviewMode);
    QCOMPARE(issues[5].action, KeyAction::ToggleFirstPageSingle);
    QCOMPARE(issues[5].other_context, KeyContext::Global);
    QCOMPARE(issues[5].other_action, KeyAction::Refresh);
    QCOMPARE(manager.GetShortcut(KeyContext::Global, KeyAction::Refresh), Keys("C"));
}

void TestKeyboardShortcutManager::load_changeGoneBackAfterTakingADefault_theDefaultStays()
{
    // M23 (the full review): the refresh's Right took the default of the
    // next image in both modes at once (since M26.5 the preview mode's
    // turning the page right); then it went back to its own default, as the
    // next item's change went back to its default, Right, the next item and
    // the previous item both F9 (a file edited by hand). The next image was
    // left without a key, and so saved.
    KeyboardShortcutManager manager;
    const QList<ShortcutLoadIssue> issues =
        manager.Load(Json(R"({"global": {"refresh": "Right"},)"
                          R"( "thumbnail_mode": {"select_next": "F9", "select_previous": "F9"}})"));
    QCOMPARE(manager.GetShortcut(KeyContext::Global, KeyAction::Refresh), Keys("F5"));
    QCOMPARE(manager.GetShortcut(KeyContext::ThumbnailMode, KeyAction::SelectNext), Keys("Right"));
    QCOMPARE(manager.GetShortcut(KeyContext::ThumbnailMode, KeyAction::SelectPrevious), Keys("F9"));
    QCOMPARE(manager.GetShortcut(KeyContext::PreviewMode, KeyAction::TurnPageRight), Keys("Right"));
    QCOMPARE(manager.GetShortcut(KeyContext::ReadingMode, KeyAction::NextImage), Keys("Right"));
    for (const ShortcutLoadIssue& issue : issues) {
        QVERIFY2(issue.kind == ShortcutLoadIssue::Kind::Conflict, qPrintable(issue.name));
    }
    QCOMPARE(issues.size(), 2);  // the next item's, then the refresh's
    const QJsonObject saved = manager.SaveToSettings();
    QVERIFY(!saved.contains(QStringLiteral("preview_mode")));
    QVERIFY(!saved.contains(QStringLiteral("reading_mode")));
}

void TestKeyboardShortcutManager::load_changeWithOneOfSeveralDefaults_theActionKeepsItsOthers()
{
    // M26 (設計重點 1.3): PgDown given to the reading mode's next page,
    // scrolling a screen keeps Space; only PgDown is taken from it. (The
    // preview mode's next page, with → and PgDown before M26.5, the other
    // way round.)
    KeyboardShortcutManager manager;
    const QList<ShortcutLoadIssue> issues =
        manager.Load(Json(R"({"reading_mode": {"next_image": "PgDown"}})"));
    QCOMPARE(Text(manager.GetShortcuts(KeyContext::ReadingMode, KeyAction::NextImage)),
             QStringLiteral("PgDown"));
    QCOMPARE(Text(manager.GetShortcuts(KeyContext::ReadingMode, KeyAction::PageDown)),
             QStringLiteral("Space"));
    QCOMPARE(issues.size(), 1);
    QCOMPARE(issues[0].kind, ShortcutLoadIssue::Kind::DefaultTaken);
    QCOMPARE(issues[0].action, KeyAction::PageDown);
    QCOMPARE(issues[0].value, QStringLiteral("PgDown"));
    QCOMPARE(issues[0].other_action, KeyAction::NextImage);

    // Changed in 1.0 (設計重點 2.7): the keys written, without the new
    // defaults; → as it was, turning the page without a key (M26.5, 設計重點
    // 4.3).
    const QList<ShortcutLoadIssue> of_1_0 =
        manager.Load(Json(R"({"preview_mode": {"next_image": "N"}})"));
    QCOMPARE(Text(manager.GetShortcuts(KeyContext::PreviewMode, KeyAction::NextImage)),
             QStringLiteral("N"));
    QCOMPARE(of_1_0.size(), 1);
    QCOMPARE(of_1_0[0].kind, ShortcutLoadIssue::Kind::NotTakenOver);
}

void TestKeyboardShortcutManager::load_keypadEnter_readAsTheMainOne()
{
    // M26-01: as 1.0 wrote the keypad's Enter recorded, or as written by
    // hand; written back as Return. In an array with Return, one key twice.
    KeyboardShortcutManager manager;
    const QList<ShortcutLoadIssue> issues =
        manager.Load(Json(R"({"global": {"refresh": ["F5", "Ctrl+Num+Enter", "Ctrl+Return"],)"
                          R"( "toggle_fullscreen": "Alt+Enter"}})"));
    QCOMPARE(Text(manager.GetShortcuts(KeyContext::Global, KeyAction::Refresh)),
             QStringLiteral("F5; Ctrl+Return"));
    QCOMPARE(Text(manager.GetShortcuts(KeyContext::Global, KeyAction::ToggleFullscreen)),
             QStringLiteral("Alt+Return"));
    QCOMPARE(issues.size(), 1);
    QCOMPARE(issues[0].kind, ShortcutLoadIssue::Kind::Repeated);
    QCOMPARE(issues[0].name, QStringLiteral("global.refresh"));
    QCOMPARE(issues[0].value, QStringLiteral("Ctrl+Return"));
    QCOMPARE(manager.SaveToSettings(),
             Json(R"({"version": 3, "global": {"refresh": ["F5", "Ctrl+Return"],)"
                  R"( "toggle_fullscreen": "Alt+Return"}})"));
}

void TestKeyboardShortcutManager::resetContext_andResetToDefaults_restoreDefaults()
{
    KeyboardShortcutManager manager;
    manager.LoadFromSettings(
        Json(R"({"global": {"go_up": "Ctrl+Up"}, "reading_mode": {"page_down": "N"}})"));
    manager.ResetContext(KeyContext::ReadingMode);
    QCOMPARE(manager.GetShortcut(KeyContext::ReadingMode, KeyAction::PageDown), Keys("Space"));
    QCOMPARE(manager.GetShortcut(KeyContext::Global, KeyAction::GoUp), Keys("Ctrl+Up"));
    manager.ResetToDefaults();
    QCOMPARE(manager.GetShortcut(KeyContext::Global, KeyAction::GoUp), Keys("Backspace"));
}

void TestKeyboardShortcutManager::saveToSettings_defaults_isEmpty()
{
    const KeyboardShortcutManager manager;
    QVERIFY(manager.SaveToSettings().isEmpty());
}

void TestKeyboardShortcutManager::saveToSettings_changedAndRemoved_keepsOnlyThoseRemovedAsEmpty()
{
    KeyboardShortcutManager manager;
    QVERIFY(manager.SetShortcuts(KeyContext::ThumbnailMode, KeyAction::SelectAll,
                                 {QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_A)}));
    QVERIFY(manager.SetShortcuts(KeyContext::Global, KeyAction::Refresh, {}));
    const QJsonObject expected{
        {QStringLiteral("thumbnail_mode"),
         QJsonObject{{QStringLiteral("select_all"), QStringLiteral("Ctrl+Shift+A")}}},
        {QStringLiteral("global"), QJsonObject{{QStringLiteral("refresh"), QString()}}},
        {QStringLiteral("version"), 3},  // this version's (M26.5)
    };
    QCOMPARE(manager.SaveToSettings(), expected);
}

void TestKeyboardShortcutManager::saveToSettings_severalKeys_writesAnArray()
{
    // 設計重點 1.4: none an empty string and one key a string, as 1.0 wrote
    // them; more an array, in order. With this version's version (M26.5).
    KeyboardShortcutManager manager;
    QVERIFY(manager.SetShortcuts(KeyContext::Global, KeyAction::Refresh, KeyList("F6; F5")));
    QVERIFY(manager.SetShortcuts(KeyContext::Global, KeyAction::GoUp, KeyList("Ctrl+Up")));
    QVERIFY(manager.SetShortcuts(KeyContext::Global, KeyAction::MoveToTrash, {}));
    QCOMPARE(
        manager.SaveToSettings(),
        Json(R"({"version": 3,)"
             R"( "global": {"refresh": ["F6", "F5"], "go_up": "Ctrl+Up", "move_to_trash": ""}})"));
}

void TestKeyboardShortcutManager::saveToSettings_loadedAgain_givesTheSameShortcuts()
{
    KeyboardShortcutManager manager;
    // A key no action has (Ctrl+D bookmarks since M18).
    QVERIFY(manager.SetShortcuts(KeyContext::Global, KeyAction::MoveToTrash,
                                 {QKeySequence(Qt::CTRL | Qt::Key_J)}));
    QVERIFY(manager.SetShortcuts(KeyContext::Global, KeyAction::ZoomIn, {}));
    // Three keys (M26).
    QVERIFY(manager.SetShortcuts(KeyContext::PreviewMode, KeyAction::NextImage,
                                 KeyList("N; PgDown; Ctrl+Shift+Right")));
    // The animation's (M26.5).
    QVERIFY(manager.SetShortcuts(KeyContext::Animation, KeyAction::NextFrame, KeyList("F; .")));
    KeyboardShortcutManager loaded;
    QVERIFY(loaded.LoadFromSettings(manager.SaveToSettings()).isEmpty());
    for (const KeyContext context : EveryKeyContext()) {
        QCOMPARE(loaded.GetAllShortcuts(context), manager.GetAllShortcuts(context));
    }
}

void TestKeyboardShortcutManager::saveToSettings_previous_keepsWhatThisVersionDoesNotKnow()
{
    // Written by a newer version: an action and a context this one does
    // not have. They stay, and its version (M26.5); what this version knows
    // follows the manager.
    const QJsonObject previous = Json(R"({
        "version": 4,
        "global": {"go_up": "Ctrl+Up", "future_action": "Ctrl+F9"},
        "thumbnail_mode": {"select_all": "Ctrl+Shift+A"},
        "future_mode": {"anything": "X"}
    })");
    KeyboardShortcutManager manager;
    manager.LoadFromSettings(previous);  // warns about the unknown names
    manager.ResetContext(KeyContext::ThumbnailMode);
    QVERIFY(manager.SetShortcuts(
        KeyContext::Global, KeyAction::GoUp,
        KeyboardShortcutManager::GetDefaultShortcuts(KeyContext::Global, KeyAction::GoUp)));
    QVERIFY(manager.SetShortcuts(KeyContext::Global, KeyAction::Refresh, {Keys("F6")}));
    const QJsonObject expected = Json(R"({
        "version": 4,
        "global": {"future_action": "Ctrl+F9", "refresh": "F6"},
        "future_mode": {"anything": "X"}
    })");
    QCOMPARE(manager.SaveToSettings(previous), expected);
}

void TestKeyboardShortcutManager::saveToSettings_newerVersionNotAWholeNumber_keptAsWritten()
{
    // A newer version that is not a whole number, or too large for an int,
    // stays as written (M26.5 code review: written as this version's, the
    // newer one would read the file as this one's). This version's for the
    // others.
    const struct {
        const char* json;
        QJsonValue saved;
    } kVersions[] = {
        {R"({"version": 3.5, "global": {"refresh": "F6"}})", 3.5},
        {R"({"version": 1e10, "global": {"refresh": "F6"}})", 1e10},
        {R"({"version": 3, "global": {"refresh": "F6"}})", 3},
        {R"({"version": "4", "global": {"refresh": "F6"}})", 3},  // not a number
    };
    for (const auto& [json, saved] : kVersions) {
        const QJsonObject previous = Json(json);
        KeyboardShortcutManager manager;
        manager.LoadFromSettings(previous);
        QCOMPARE(manager.SaveToSettings(previous).value(QStringLiteral("version")), saved);
    }
}

void TestKeyboardShortcutManager::saveToSettings_everyActionAndKindOfKey_readBackTheSame()
{
    // M26 (設計重點 1.6): written, then read, every action with keys of
    // every kind, none, one or more: the same keys.
    const ShortcutsOfEveryAction shortcuts = KeysForEveryAction();
    // None, one, two, three in turn: there were keys enough.
    qsizetype i = 0;
    for (const auto& [where, sequences] : shortcuts) {
        QCOMPARE(sequences.size(), i++ % (KeyboardShortcutManager::kMaxShortcuts + 1));
    }
    KeyboardShortcutManager written;
    for (const auto& [where, sequences] : shortcuts) {
        QVERIFY(written.SetShortcuts(where.first, where.second, {}));
    }
    for (const auto& [where, sequences] : shortcuts) {
        QVERIFY2(written.SetShortcuts(where.first, where.second, sequences),
                 qPrintable(Text(sequences)));
    }

    KeyboardShortcutManager read;
    QVERIFY(read.Load(written.SaveToSettings()).isEmpty());
    for (const auto& [where, sequences] : shortcuts) {
        const QList<QKeySequence> keys = read.GetShortcuts(where.first, where.second);
        QVERIFY2(keys == sequences,
                 qPrintable(QStringLiteral("%1: %2, not %3")
                                .arg(KeyActionName(where.second), Text(keys), Text(sequences))));
    }
}

void TestKeyboardShortcutManager::load_everyActionAndKindOfKey_writtenBackTheSame()
{
    // M26 (設計重點 1.6): read, then written, the same settings: the reading
    // and the writing agree both ways. An empty string, strings, arrays.
    const QJsonObject settings = SettingsOf(KeysForEveryAction());
    QSet<QJsonValue::Type> kinds;
    for (const QJsonValue& actions : settings) {
        for (const QJsonValue& value : actions.toObject()) {
            kinds.insert(value.isString() && value.toString().isEmpty() ? QJsonValue::Null
                                                                        : value.type());
        }
    }
    QCOMPARE(kinds, (QSet{QJsonValue::Null, QJsonValue::String, QJsonValue::Array}));

    KeyboardShortcutManager manager;
    QVERIFY(manager.Load(settings).isEmpty());
    QCOMPARE(manager.SaveToSettings(), settings);
}

void TestKeyboardShortcutManager::load_settingsOf1_0_readAsBeforeAndWrittenWithTheVersion()
{
    // 1.0 wrote a string for a key, an empty one for none (M26, 設計重點
    // 1.4): read as before, and written back as they were, strings still;
    // with this version's (M26.5, 設計重點 4.1). The next page without →:
    // turning the page right without a key, → as it was (設計重點 4.3).
    const QJsonObject settings = Json(R"({
        "global": {"refresh": "Ctrl+R", "go_up": ""},
        "preview_mode": {"next_image": "N", "first_image": "Ctrl+K, Ctrl+Home"}
    })");
    KeyboardShortcutManager manager;
    QVERIFY(manager.LoadFromSettings(settings).isEmpty());
    QCOMPARE(Text(manager.GetShortcuts(KeyContext::Global, KeyAction::Refresh)),
             QStringLiteral("Ctrl+R"));
    QVERIFY(manager.GetShortcuts(KeyContext::Global, KeyAction::GoUp).isEmpty());
    QCOMPARE(Text(manager.GetShortcuts(KeyContext::PreviewMode, KeyAction::NextImage)),
             QStringLiteral("N"));
    QCOMPARE(Text(manager.GetShortcuts(KeyContext::PreviewMode, KeyAction::FirstImage)),
             QStringLiteral("Ctrl+K, Ctrl+Home"));
    QVERIFY(manager.GetShortcuts(KeyContext::PreviewMode, KeyAction::TurnPageRight).isEmpty());
    QCOMPARE(manager.SaveToSettings(), Json(R"({
        "version": 3,
        "global": {"refresh": "Ctrl+R", "go_up": ""},
        "preview_mode": {"next_image": "N", "first_image": "Ctrl+K, Ctrl+Home",
                         "turn_page_right": ""}
    })"));
}

void TestKeyboardShortcutManager::load_earlierVersion_asTableTwo_data()
{
    // M26.5 (docs/milestones/M26.5-shared-actions.md, 設計重點 4, 表 2): the
    // shortcuts of 1.0 and 1.1.0, without a version, and what they are in
    // this one: "context.action=keys", the keys as Text() writes them.
    QTest::addColumn<QByteArray>("earlier");
    QTest::addColumn<QStringList>("keys");
    QTest::newRow("none of those changed") << QByteArray(R"({"global": {"refresh": "F6"}})")
                                           << QStringList{"global.refresh=F6",
                                                          "global.zoom_in=Ctrl+=; Ctrl++",
                                                          "global.zoom_out=Ctrl+-",
                                                          "global.next_folder=Alt+Down",
                                                          "global.quit=Alt+F4; Ctrl+Q",
                                                          "animation.toggle_animation=P",
                                                          "preview_mode.turn_page_right=Right",
                                                          "preview_mode.next_image=PgDown"};
    QTest::newRow("the preview mode's zooming in")
        << QByteArray(R"({"preview_mode": {"zoom_in": ["Ctrl+=", "Z"]}})")
        << QStringList{"global.zoom_in=Ctrl+=; Z"};
    QTest::newRow("the preview and the reading mode's")
        << QByteArray(R"({"preview_mode": {"zoom_in": ["Ctrl+=", "Z"]},)"
                      R"( "reading_mode": {"zoom_in": ["Ctrl+=", "X"]}})")
        << QStringList{"global.zoom_in=Ctrl+=; Z; X"};
    QTest::newRow("the thumbnail size, the others not changed")
        << QByteArray(R"({"thumbnail_mode": {"increase_size": ["Ctrl+=", "Z"]}})")
        << QStringList{"global.zoom_in=Ctrl+=; Z"};
    QTest::newRow("the reading mode's animation")
        << QByteArray(R"({"reading_mode": {"toggle_animation": "O"}})")
        << QStringList{"animation.toggle_animation=O"};
    QTest::newRow("the next page with Right and N")
        << QByteArray(R"({"preview_mode": {"next_image": ["Right", "PgDown", "N"]}})")
        << QStringList{"preview_mode.turn_page_right=Right", "preview_mode.next_image=PgDown; N"};
    QTest::newRow("the next page without Right")
        << QByteArray(R"({"preview_mode": {"next_image": "PgDown"}})")
        << QStringList{"preview_mode.next_image=PgDown", "preview_mode.turn_page_right="};
    QTest::newRow("the next and the previous page swapped")
        << QByteArray(R"({"preview_mode": {"next_image": ["Left", "PgDown"],)"
                      R"( "previous_image": ["Right", "PgUp"]}})")
        << QStringList{"preview_mode.next_image=Left; PgDown",
                       "preview_mode.previous_image=Right; PgUp",
                       "preview_mode.turn_page_right=", "preview_mode.turn_page_left="};
    QTest::newRow("the thumbnail mode's next folder")
        << QByteArray(R"({"thumbnail_mode": {"next_folder": ["Ctrl+Right", "N"]}})")
        << QStringList{"global.next_folder=Ctrl+Right; N"};
    QTest::newRow("exit") << QByteArray(R"({"global": {"quit": "Ctrl+W"}})")
                          << QStringList{"global.quit=Ctrl+W"};
}

void TestKeyboardShortcutManager::load_earlierVersion_asTableTwo()
{
    QFETCH(QByteArray, earlier);
    QFETCH(QStringList, keys);
    KeyboardShortcutManager manager;
    // What was converted noted (設計重點 4.6); nothing left out.
    for (const ShortcutLoadIssue& issue : manager.Load(Json(earlier.constData()))) {
        QVERIFY2(issue.kind == ShortcutLoadIssue::Kind::Converted ||
                     issue.kind == ShortcutLoadIssue::Kind::NotTakenOver,
                 qPrintable(KeyboardShortcutManager::Describe(issue)));
    }
    for (const QString& entry : keys) {
        const QString where = entry.section(u'=', 0, 0);
        const std::optional<KeyContext> context = KeyContextFromName(where.section(u'.', 0, 0));
        const std::optional<KeyAction> action = KeyActionFromName(where.section(u'.', 1));
        QVERIFY2(context && action, qPrintable(where));
        QVERIFY2(Text(manager.GetShortcuts(*context, *action)) == entry.section(u'=', 1),
                 qPrintable(QStringLiteral("%1: %2").arg(
                     where, Text(manager.GetShortcuts(*context, *action)))));
    }
}

void TestKeyboardShortcutManager::load_earlierVersion_everyActionSetOnce_movedFromEachMode()
{
    // 設計重點 4.2: every action set once since 1.2.0 (表 1), as each mode of
    // 1.0 and 1.1.0 had it, with its name there.
    const struct {
        const char* before;
        KeyContext context;
        KeyAction action;
    } kMoved[] = {
        {"preview_mode.zoom_in", KeyContext::Global, KeyAction::ZoomIn},
        {"reading_mode.zoom_in", KeyContext::Global, KeyAction::ZoomIn},
        {"thumbnail_mode.increase_size", KeyContext::Global, KeyAction::ZoomIn},
        {"preview_mode.zoom_out", KeyContext::Global, KeyAction::ZoomOut},
        {"reading_mode.zoom_out", KeyContext::Global, KeyAction::ZoomOut},
        {"thumbnail_mode.decrease_size", KeyContext::Global, KeyAction::ZoomOut},
        {"preview_mode.next_folder", KeyContext::Global, KeyAction::NextFolder},
        {"reading_mode.next_folder", KeyContext::Global, KeyAction::NextFolder},
        {"thumbnail_mode.next_folder", KeyContext::Global, KeyAction::NextFolder},
        {"preview_mode.previous_folder", KeyContext::Global, KeyAction::PreviousFolder},
        {"reading_mode.previous_folder", KeyContext::Global, KeyAction::PreviousFolder},
        {"thumbnail_mode.previous_folder", KeyContext::Global, KeyAction::PreviousFolder},
        {"preview_mode.toggle_animation", KeyContext::Animation, KeyAction::ToggleAnimation},
        {"reading_mode.toggle_animation", KeyContext::Animation, KeyAction::ToggleAnimation},
        {"preview_mode.next_frame", KeyContext::Animation, KeyAction::NextFrame},
        {"reading_mode.next_frame", KeyContext::Animation, KeyAction::NextFrame},
        {"preview_mode.previous_frame", KeyContext::Animation, KeyAction::PreviousFrame},
        {"reading_mode.previous_frame", KeyContext::Animation, KeyAction::PreviousFrame},
        {"preview_mode.speed_up_animation", KeyContext::Animation, KeyAction::SpeedUpAnimation},
        {"reading_mode.speed_up_animation", KeyContext::Animation, KeyAction::SpeedUpAnimation},
        {"preview_mode.slow_down_animation", KeyContext::Animation, KeyAction::SlowDownAnimation},
        {"reading_mode.slow_down_animation", KeyContext::Animation, KeyAction::SlowDownAnimation},
        {"preview_mode.reset_animation_speed", KeyContext::Animation,
         KeyAction::ResetAnimationSpeed},
        {"reading_mode.reset_animation_speed", KeyContext::Animation,
         KeyAction::ResetAnimationSpeed},
        {"preview_mode.toggle_animation_autoplay", KeyContext::Animation,
         KeyAction::ToggleAnimationAutoplay},
        {"reading_mode.toggle_animation_autoplay", KeyContext::Animation,
         KeyAction::ToggleAnimationAutoplay},
        {"preview_mode.toggle_animation_loop", KeyContext::Animation,
         KeyAction::ToggleAnimationLoop},
        {"reading_mode.toggle_animation_loop", KeyContext::Animation,
         KeyAction::ToggleAnimationLoop},
    };
    for (const auto& moved : kMoved) {
        const QString before = QString::fromLatin1(moved.before);
        KeyboardShortcutManager manager;
        const QList<ShortcutLoadIssue> issues = manager.Load(QJsonObject{
            {before.section(u'.', 0, 0),
             QJsonObject{{before.section(u'.', 1), QStringLiteral("Ctrl+Alt+Shift+Q")}}}});
        QVERIFY2(Text(manager.GetShortcuts(moved.context, moved.action)) ==
                     QStringLiteral("Ctrl+Alt+Shift+Q"),
                 moved.before);
        QVERIFY2(issues.size() == 1, moved.before);
        QCOMPARE(issues[0].kind, ShortcutLoadIssue::Kind::Converted);
        QCOMPARE(issues[0].name, before);
        QCOMPARE(issues[0].other_context, moved.context);
        QCOMPARE(issues[0].other_action, moved.action);
    }
}

void TestKeyboardShortcutManager::load_earlierVersion_stringsOf1_0AndArraysOf1_1_0_bothConverted()
{
    // 1.0 wrote a string for a key and an empty one for none; 1.1.0 an array
    // for more keys (M26, 設計重點 1.4). Both converted.
    KeyboardShortcutManager of_1_0;
    QVERIFY(of_1_0
                .LoadFromSettings(
                    Json(R"({"preview_mode": {"zoom_in": "Z", "zoom_out": "", "next_image": "N"},)"
                         R"( "reading_mode": {"next_folder": "Ctrl+N"}})"))
                .isEmpty());
    QCOMPARE(Text(of_1_0.GetShortcuts(KeyContext::Global, KeyAction::ZoomIn)), QStringLiteral("Z"));
    QVERIFY(of_1_0.GetShortcuts(KeyContext::Global, KeyAction::ZoomOut).isEmpty());
    QCOMPARE(Text(of_1_0.GetShortcuts(KeyContext::Global, KeyAction::NextFolder)),
             QStringLiteral("Ctrl+N"));
    QCOMPARE(Text(of_1_0.GetShortcuts(KeyContext::PreviewMode, KeyAction::NextImage)),
             QStringLiteral("N"));
    QVERIFY(of_1_0.GetShortcuts(KeyContext::PreviewMode, KeyAction::TurnPageRight).isEmpty());

    KeyboardShortcutManager of_1_1;
    QVERIFY(of_1_1
                .LoadFromSettings(
                    Json(R"({"preview_mode": {"zoom_in": ["Z", "Ctrl+="], "zoom_out": [],)"
                         R"( "previous_image": ["Left", "B"]},)"
                         R"( "reading_mode": {"next_folder": ["Ctrl+N", "Ctrl+Right"]}})"))
                .isEmpty());
    QCOMPARE(Text(of_1_1.GetShortcuts(KeyContext::Global, KeyAction::ZoomIn)),
             QStringLiteral("Z; Ctrl+="));
    QVERIFY(of_1_1.GetShortcuts(KeyContext::Global, KeyAction::ZoomOut).isEmpty());
    QCOMPARE(Text(of_1_1.GetShortcuts(KeyContext::Global, KeyAction::NextFolder)),
             QStringLiteral("Ctrl+N; Ctrl+Right"));
    QCOMPARE(Text(of_1_1.GetShortcuts(KeyContext::PreviewMode, KeyAction::PreviousImage)),
             QStringLiteral("B"));
    QCOMPARE(Text(of_1_1.GetShortcuts(KeyContext::PreviewMode, KeyAction::TurnPageLeft)),
             QStringLiteral("Left"));
}

void TestKeyboardShortcutManager::load_earlierVersion_moreThanThreeTogether_theFirstThreeKept()
{
    // 設計重點 4.2 (待確認問題 5): the keys of the modes that changed it, in
    // the order of the preview, the reading and the thumbnail mode, each
    // once; the first three kept, the others left out and said.
    const auto converted = [](const ShortcutLoadIssue& issue) {
        return issue.kind == ShortcutLoadIssue::Kind::Converted;
    };
    KeyboardShortcutManager manager;
    QList<ShortcutLoadIssue> issues =
        manager.Load(Json(R"({"preview_mode": {"zoom_in": ["Ctrl+=", "Z"]},)"
                          R"( "reading_mode": {"zoom_in": ["Ctrl+=", "X", "Y"]},)"
                          R"( "thumbnail_mode": {"increase_size": "W"}})"));
    QCOMPARE(Text(manager.GetShortcuts(KeyContext::Global, KeyAction::ZoomIn)),
             QStringLiteral("Ctrl+=; Z; X"));
    QCOMPARE(std::count_if(issues.cbegin(), issues.cend(), converted), 3);
    issues.removeIf(converted);
    QCOMPARE(issues.size(), 1);
    QCOMPARE(issues[0].kind, ShortcutLoadIssue::Kind::TooManyKeys);
    QCOMPARE(issues[0].name, QStringLiteral("global.zoom_in"));
    QCOMPARE(issues[0].value, QStringLiteral("Y; W"));

    // The same keys in each: once, nothing left out.
    issues = manager.Load(Json(R"({"preview_mode": {"zoom_out": ["Ctrl+-", "Z"]},)"
                               R"( "reading_mode": {"zoom_out": ["Z", "Ctrl+-"]},)"
                               R"( "thumbnail_mode": {"decrease_size": "Ctrl+-"}})"));
    QCOMPARE(Text(manager.GetShortcuts(KeyContext::Global, KeyAction::ZoomOut)),
             QStringLiteral("Ctrl+-; Z"));
    QCOMPARE(std::count_if(issues.cbegin(), issues.cend(), converted), issues.size());
}

void TestKeyboardShortcutManager::load_earlierVersion_conflictAfterwards_asWhenReading()
{
    // 設計重點 4.5: what was a mode's and is global now can have a key of
    // another mode. As settings are read (M26): an action not changed loses
    // only that key; of two changes, one goes back to its defaults, the one
    // moved (global, read before the modes).
    const auto converted = [](const ShortcutLoadIssue& issue) {
        return issue.kind == ShortcutLoadIssue::Kind::Converted;
    };
    KeyboardShortcutManager manager;
    QList<ShortcutLoadIssue> issues = manager.Load(Json(R"({"reading_mode": {"zoom_in": "R"}})"));
    QCOMPARE(Text(manager.GetShortcuts(KeyContext::Global, KeyAction::ZoomIn)),
             QStringLiteral("R"));
    QVERIFY(manager.GetShortcuts(KeyContext::PreviewMode, KeyAction::RotateClockwise).isEmpty());
    issues.removeIf(converted);
    QCOMPARE(issues.size(), 1);
    QCOMPARE(issues[0].kind, ShortcutLoadIssue::Kind::DefaultTaken);
    QCOMPARE(issues[0].context, KeyContext::PreviewMode);
    QCOMPARE(issues[0].action, KeyAction::RotateClockwise);
    QCOMPARE(issues[0].other_context, KeyContext::Global);
    QCOMPARE(issues[0].other_action, KeyAction::ZoomIn);

    issues = manager.Load(Json(R"({"preview_mode": {"rotate_clockwise": "Z"},)"
                               R"( "reading_mode": {"zoom_in": "Z"}})"));
    QCOMPARE(Text(manager.GetShortcuts(KeyContext::Global, KeyAction::ZoomIn)),
             QStringLiteral("Ctrl+=; Ctrl++"));
    QCOMPARE(Text(manager.GetShortcuts(KeyContext::PreviewMode, KeyAction::RotateClockwise)),
             QStringLiteral("Z"));
    issues.removeIf(converted);
    QCOMPARE(issues.size(), 1);
    QCOMPARE(issues[0].kind, ShortcutLoadIssue::Kind::Conflict);
    QCOMPARE(issues[0].context, KeyContext::Global);
    QCOMPARE(issues[0].action, KeyAction::ZoomIn);
    QCOMPARE(issues[0].other_context, KeyContext::PreviewMode);
    QCOMPARE(issues[0].other_action, KeyAction::RotateClockwise);
}

void TestKeyboardShortcutManager::load_earlierVersion_altUpGivenToUp_staysWithIt()
{
    // M26.5-02: Alt+↑, the previous folder's since 1.2.0, given to Up in
    // 1.0 or 1.1.0 (as Windows' File Explorer has it) stays there; the
    // previous folder, not changed, goes without it (設計重點 4.5).
    KeyboardShortcutManager manager;
    QList<ShortcutLoadIssue> issues = manager.Load(Json(R"({"global": {"go_up": "Alt+Up"}})"));
    QCOMPARE(Text(manager.GetShortcuts(KeyContext::Global, KeyAction::GoUp)),
             QStringLiteral("Alt+Up"));
    QVERIFY(manager.GetShortcuts(KeyContext::Global, KeyAction::PreviousFolder).isEmpty());
    QCOMPARE(Text(manager.GetShortcuts(KeyContext::Global, KeyAction::NextFolder)),
             QStringLiteral("Alt+Down"));
    issues.removeIf([](const ShortcutLoadIssue& issue) { return issue.IsNote(); });
    QCOMPARE(issues.size(), 1);
    QCOMPARE(issues[0].kind, ShortcutLoadIssue::Kind::DefaultTaken);
    QCOMPARE(issues[0].action, KeyAction::PreviousFolder);
    QCOMPARE(issues[0].value, QStringLiteral("Alt+Up"));
    QCOMPARE(issues[0].other_action, KeyAction::GoUp);
}

void TestKeyboardShortcutManager::load_earlierVersion_newNamesToo_theNewOnesKept()
{
    // Without a version, with this version's names too (edited by hand):
    // those are read; the earlier ones for the same actions left out, as
    // names this version does not know.
    KeyboardShortcutManager manager;
    const QList<ShortcutLoadIssue> issues = manager.Load(
        Json(R"({"global": {"zoom_in": "Z"},)"
             R"( "preview_mode": {"zoom_in": "X", "next_image": "N", "turn_page_right": "T"}})"));
    QCOMPARE(Text(manager.GetShortcuts(KeyContext::Global, KeyAction::ZoomIn)),
             QStringLiteral("Z"));
    QCOMPARE(Text(manager.GetShortcuts(KeyContext::PreviewMode, KeyAction::NextImage)),
             QStringLiteral("N"));
    QCOMPARE(Text(manager.GetShortcuts(KeyContext::PreviewMode, KeyAction::TurnPageRight)),
             QStringLiteral("T"));
    QCOMPARE(issues.size(), 1);
    QCOMPARE(issues[0].kind, ShortcutLoadIssue::Kind::UnknownAction);
    QCOMPARE(issues[0].name, QStringLiteral("preview_mode.zoom_in"));
}

void TestKeyboardShortcutManager::load_earlierVersion_contextNotAnObject_stillConverted()
{
    // Without a version, global not an object (edited by hand): the modes'
    // keys of the actions set once since go there all the same, and what was
    // written there is said as when nothing is converted (M26.5 code review:
    // those keys were left out as names not known).
    KeyboardShortcutManager manager;
    const QList<ShortcutLoadIssue> issues =
        manager.Load(Json(R"({"global": null, "preview_mode": {"zoom_in": "Z"}})"));
    QCOMPARE(Text(manager.GetShortcuts(KeyContext::Global, KeyAction::ZoomIn)),
             QStringLiteral("Z"));
    QCOMPARE(issues.size(), 2);
    QCOMPARE(issues[0].kind, ShortcutLoadIssue::Kind::Converted);
    QCOMPARE(issues[0].name, QStringLiteral("preview_mode.zoom_in"));
    QCOMPARE(issues[1].kind, ShortcutLoadIssue::Kind::NotAnObject);
    QCOMPARE(issues[1].name, QStringLiteral("global"));
    // Nothing converted: global said once, by Load(), as before.
    KeyboardShortcutManager unchanged;
    const QList<ShortcutLoadIssue> said = unchanged.Load(Json(R"({"global": "F5"})"));
    QCOMPARE(said.size(), 1);
    QCOMPARE(said[0].kind, ShortcutLoadIssue::Kind::NotAnObject);
    QCOMPARE(said[0].name, QStringLiteral("global"));
}

void TestKeyboardShortcutManager::load_versionOfThisOneOrLater_notConverted()
{
    // 設計重點 4.1: with a version, 3 since 1.2.0, read as written: the names
    // of the earlier versions not known. A newer version's too.
    for (const int version : {3, 4}) {
        KeyboardShortcutManager manager;
        const QByteArray json =
            QStringLiteral(
                R"({"version": %1, "preview_mode": {"next_image": "N", "zoom_in": "X"}})")
                .arg(version)
                .toLatin1();
        const QList<ShortcutLoadIssue> issues = manager.Load(Json(json.constData()));
        QCOMPARE(Text(manager.GetShortcuts(KeyContext::PreviewMode, KeyAction::NextImage)),
                 QStringLiteral("N"));
        QCOMPARE(Text(manager.GetShortcuts(KeyContext::PreviewMode, KeyAction::TurnPageRight)),
                 QStringLiteral("Right"));
        QCOMPARE(Text(manager.GetShortcuts(KeyContext::Global, KeyAction::ZoomIn)),
                 QStringLiteral("Ctrl+=; Ctrl++"));
        QCOMPARE(issues.size(), 1);
        QCOMPARE(issues[0].kind, ShortcutLoadIssue::Kind::UnknownAction);
        QCOMPARE(issues[0].name, QStringLiteral("preview_mode.zoom_in"));
    }
    // An earlier one written: converted.
    KeyboardShortcutManager earlier;
    earlier.Load(Json(R"({"version": 2, "preview_mode": {"zoom_in": "Z"}})"));
    QCOMPARE(Text(earlier.GetShortcuts(KeyContext::Global, KeyAction::ZoomIn)),
             QStringLiteral("Z"));
    // Not a number (edited by hand): read as this version's, and said.
    KeyboardShortcutManager manager;
    const QList<ShortcutLoadIssue> issues =
        manager.Load(Json(R"({"version": "3", "preview_mode": {"next_image": "N"}})"));
    QCOMPARE(Text(manager.GetShortcuts(KeyContext::PreviewMode, KeyAction::TurnPageRight)),
             QStringLiteral("Right"));
    QCOMPARE(issues.size(), 1);
    QCOMPARE(issues[0].kind, ShortcutLoadIssue::Kind::NotAVersion);
    QCOMPARE(issues[0].name, QStringLiteral("version"));
    QCOMPARE(issues[0].value, QStringLiteral("\"3\""));
    QVERIFY2(KeyboardShortcutManager::Describe(issues[0]).contains(
                 QStringLiteral("keyboard_shortcuts.version")),
             qPrintable(KeyboardShortcutManager::Describe(issues[0])));
}

void TestKeyboardShortcutManager::load_earlierVersion_notesWhatWasConverted()
{
    // 設計重點 4.6: what was converted is noted for the log, apart from the
    // warnings (LoadFromSettings()): the actions moved in the order of the
    // table, then → and ←.
    const QJsonObject earlier = Json(
        R"({"preview_mode": {"next_image": ["Right", "N"], "previous_image": "B", "zoom_in": "Z"}})");
    KeyboardShortcutManager manager;
    const QList<ShortcutLoadIssue> issues = manager.Load(earlier);
    QCOMPARE(issues.size(), 3);
    QCOMPARE(issues[0].kind, ShortcutLoadIssue::Kind::Converted);
    QCOMPARE(issues[0].name, QStringLiteral("preview_mode.zoom_in"));
    QVERIFY(issues[0].value.isEmpty());  // all its keys
    QCOMPARE(issues[0].other_context, KeyContext::Global);
    QCOMPARE(issues[0].other_action, KeyAction::ZoomIn);
    QCOMPARE(issues[1].kind, ShortcutLoadIssue::Kind::Converted);
    QCOMPARE(issues[1].name, QStringLiteral("preview_mode.next_image"));
    QCOMPARE(issues[1].value, QStringLiteral("Right"));
    QCOMPARE(issues[1].other_context, KeyContext::PreviewMode);
    QCOMPARE(issues[1].other_action, KeyAction::TurnPageRight);
    QCOMPARE(issues[2].kind, ShortcutLoadIssue::Kind::NotTakenOver);
    QCOMPARE(issues[2].name, QStringLiteral("preview_mode.turn_page_left"));
    QCOMPARE(issues[2].value, QStringLiteral("Left"));
    QCOMPARE(issues[2].context, KeyContext::PreviewMode);
    QCOMPARE(issues[2].action, KeyAction::TurnPageLeft);
    QCOMPARE(issues[2].other_context, KeyContext::PreviewMode);
    QCOMPARE(issues[2].other_action, KeyAction::PreviousImage);
    const QString moved = KeyboardShortcutManager::Describe(issues[0]);
    QVERIFY2(moved.contains(QStringLiteral("keyboard_shortcuts.preview_mode.zoom_in")) &&
                 moved.contains(QStringLiteral("keyboard_shortcuts.global.zoom_in")),
             qPrintable(moved));
    const QString kept = KeyboardShortcutManager::Describe(issues[2]);
    QVERIFY2(kept.contains(QStringLiteral("keyboard_shortcuts.preview_mode.turn_page_left")) &&
                 kept.contains(QStringLiteral("keyboard_shortcuts.preview_mode.previous_image")) &&
                 kept.contains(QStringLiteral("Left")),
             qPrintable(kept));

    // For the log: notes apart from the warnings.
    KeyboardShortcutManager logged;
    QStringList notes;
    QVERIFY(logged.LoadFromSettings(earlier, &notes).isEmpty());
    QCOMPARE(notes, (QStringList{moved, KeyboardShortcutManager::Describe(issues[1]), kept}));
    QCOMPARE(logged.LoadFromSettings(Json(R"({"preview_mode": {"zoom_in": "Ctrl+Nope"}})"), &notes)
                 .size(),
             1);  // not a key: a warning
    QCOMPARE(notes.size(), 1);
}

void TestKeyboardShortcutManager::saveToSettings_earlierVersionLoaded_onlyTheNewNamesAndTheVersion()
{
    // 設計重點 4.1: written as this version's, with its version: the earlier
    // names not kept, converted once. Read again, the same.
    const QJsonObject earlier = Json(R"({
        "global": {"quit": "Ctrl+W"},
        "preview_mode": {"zoom_in": ["Ctrl+=", "Z"], "next_image": ["Right", "PgDown", "N"]},
        "reading_mode": {"toggle_animation": "O"},
        "thumbnail_mode": {"next_folder": "Ctrl+Right"}
    })");
    KeyboardShortcutManager manager;
    manager.Load(earlier);
    const QJsonObject saved = manager.SaveToSettings(earlier);
    QCOMPARE(saved, Json(R"({
        "version": 3,
        "animation": {"toggle_animation": "O"},
        "global": {"quit": "Ctrl+W", "zoom_in": ["Ctrl+=", "Z"], "next_folder": "Ctrl+Right"},
        "preview_mode": {"next_image": ["PgDown", "N"]}
    })"));
    KeyboardShortcutManager again;
    QVERIFY(again.Load(saved).isEmpty());
    for (const KeyContext context : EveryKeyContext()) {
        QCOMPARE(again.GetAllShortcuts(context), manager.GetAllShortcuts(context));
    }
    QCOMPARE(again.SaveToSettings(saved), saved);
}

void TestKeyboardShortcutManager::getDefaultShortcuts_afterAChange_areStillTheDefaults()
{
    KeyboardShortcutManager manager;
    QVERIFY(manager.SetShortcuts(KeyContext::Global, KeyAction::Refresh,
                                 KeyList("Ctrl+R; Ctrl+Shift+R")));
    QCOMPARE(
        Text(KeyboardShortcutManager::GetDefaultShortcuts(KeyContext::Global, KeyAction::Refresh)),
        QStringLiteral("F5"));
    QVERIFY(
        KeyboardShortcutManager::GetDefaultShortcuts(KeyContext::Global, KeyAction::OpenExternally)
            .isEmpty());
}

void TestKeyboardShortcutManager::hasAction_theActionsOfTheContext_withOrWithoutAKey()
{
    // What a mouse button may do in a mode (M26): an action of the mode or a
    // global one, as the shortcuts tab lists them.
    QVERIFY(KeyboardShortcutManager::HasAction(KeyContext::Global, KeyAction::ToggleFullscreen));
    QVERIFY(KeyboardShortcutManager::HasAction(KeyContext::Global,
                                               KeyAction::BookmarkManager));  // no key
    QVERIFY(!KeyboardShortcutManager::HasAction(KeyContext::Global, KeyAction::NextImage));
    QVERIFY(KeyboardShortcutManager::HasAction(KeyContext::PreviewMode, KeyAction::LeaveMode));
    QVERIFY(KeyboardShortcutManager::HasAction(KeyContext::PreviewMode,
                                               KeyAction::InputZoom));  // no key
    QVERIFY(!KeyboardShortcutManager::HasAction(KeyContext::PreviewMode, KeyAction::ScrollToTop));
    QVERIFY(
        !KeyboardShortcutManager::HasAction(KeyContext::PreviewMode, KeyAction::ToggleFullscreen));
    QVERIFY(KeyboardShortcutManager::HasAction(KeyContext::ReadingMode, KeyAction::ScrollToTop));
    QVERIFY(
        !KeyboardShortcutManager::HasAction(KeyContext::ReadingMode, KeyAction::RotateClockwise));
    QVERIFY(KeyboardShortcutManager::HasAction(KeyContext::ThumbnailMode, KeyAction::SelectAll));
    QVERIFY(!KeyboardShortcutManager::HasAction(KeyContext::ThumbnailMode, KeyAction::NextImage));
    // Where they are since M26.5: the global zooming, the animation's group.
    QVERIFY(KeyboardShortcutManager::HasAction(KeyContext::Global, KeyAction::ZoomIn));
    QVERIFY(!KeyboardShortcutManager::HasAction(KeyContext::PreviewMode, KeyAction::ZoomIn));
    QVERIFY(KeyboardShortcutManager::HasAction(KeyContext::Animation, KeyAction::NextFrame));
    QVERIFY(!KeyboardShortcutManager::HasAction(KeyContext::ReadingMode, KeyAction::NextFrame));

    // The same as the actions a manager has.
    const KeyboardShortcutManager manager;
    for (const KeyContext context : EveryKeyContext()) {
        for (const auto& [action, keys] : manager.GetAllShortcuts(context)) {
            QVERIFY2(KeyboardShortcutManager::HasAction(context, action),
                     qPrintable(KeyActionName(action)));
        }
    }
}

}  // namespace tsuzuku

QTEST_MAIN(tsuzuku::TestKeyboardShortcutManager)
#include "test_KeyboardShortcutManager.moc"
