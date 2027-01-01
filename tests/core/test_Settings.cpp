#include <memory>
#include <optional>
#include <utility>

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QTemporaryDir>
#include <QTest>

#include "core/AnimationSpeed.h"
#include "core/KeyAction.h"
#include "core/MouseInput.h"
#include "core/Settings.h"
#include "core/UiLanguage.h"
#include "core/WindowLayout.h"

namespace tsuzuku {

class TestSettings : public QObject {
    Q_OBJECT

private slots:
    void load_fileIsAFolder_saveRefusedIsTold();
    void init();
    void load_missingFile_usesDefaults();
    void load_missingFile_languageAndFallbackEncodingByTheSystem();
    void load_existingFile_keepsItsLanguageAndFallbackEncoding();
    void load_languages_systemAndSimplifiedChineseAccepted();
    void showBookmarksBar_default_isHiddenAndWrittenBack();
    void setBarMode_eachBar_isSavedByItsName();
    void load_barModeInvalid_usesShown();
    void load_version130AutoHide_layoutTakesItOver_data();
    void load_version130AutoHide_layoutTakesItOver();
    void load_version130AutoHideWithLayoutSet_layoutKept();
    void setBarMode_leftBar_isSavedByItsName();
    void load_leftBarInvalid_usesAutoHide();
    void setLeftPanel_values_areSavedAndReadBack();
    void load_leftPanelInvalid_usesDefaults();
    void save_thenLoad_keepsValues();
    void setAtLastPage_eachValue_isSavedByItsName_data();
    void setAtLastPage_eachValue_isSavedByItsName();
    void setPreviewInterpolation_eachValue_isSavedByItsName_data();
    void setPreviewInterpolation_eachValue_isSavedByItsName();
    void load_previewInterpolationInvalid_usesAuto();
    void setPreviewAnimation_values_areSavedAndReadBack();
    void load_animationSpeedNotOneOfTheSpeeds_usesOne_data();
    void load_animationSpeedNotOneOfTheSpeeds_usesOne();
    void stepAnimationSpeed_steps_goThroughTheSpeedsAndStopAtTheEnds();
    void setPreviewAnimationFramesAtOnce_values_areSavedAndReadBack();
    void load_animationFramesAtOnce_checksRange_data();
    void load_animationFramesAtOnce_checksRange();
    void setPreviewAnimationStopWhenTooSlow_values_areSavedAndReadBack();
    void load_animationTooSlowNotStopOrPlay_stops();
    void setPreviewAnimationDoublePage_eachValue_isSavedByItsName_data();
    void setPreviewAnimationDoublePage_eachValue_isSavedByItsName();
    void setDoublePage_values_areSavedAndReadBack();
    void setPreviewDisplayMode_customScale_isSavedByItsName();
    void setReadingMode_values_areSavedAndReadBack();
    void setReadingMode_valuesOutOfRange_areClamped();
    void load_readingModeInvalidValues_useDefaults();
    void setOpenImageMode_values_areSavedAndReadBack();
    void load_openImageModeInvalid_usesThePreview();
    void load_openImagesOfBefore_takenOverAndDropped();
    void setOpenFolderMode_values_areSavedAndReadBack();
    void load_openFolderModeInvalid_usesThePreview();
    void load_doublePageInvalidValues_useDefaults();
    void save_writesEveryKnownKey();
    void load_archiveInvalidValues_useDefaults();
    void setFallbackFilenameEncoding_eachValue_isSavedByItsName_data();
    void setFallbackFilenameEncoding_eachValue_isSavedByItsName();
    void load_invalidValues_useDefaults();
    void load_maxLogFilesOutOfRange_usesDefault_data();
    void load_maxLogFilesOutOfRange_usesDefault();
    void load_readingHistoryLimit_checksRange_data();
    void load_readingHistoryLimit_checksRange();
    void setReadingHistoryLimit_outOfRange_isClamped();
    void setStartupOpen_eachValue_isSavedByItsName_data();
    void setStartupOpen_eachValue_isSavedByItsName();
    void setLastView_values_areSavedAndReadBack();
    void load_startupAndLastViewInvalid_useDefaults();
    void setExternalPrograms_list_isSavedWithTheFirstForBefore();
    void load_oneExternalProgramOfBefore_becomesTheFirst();
    void load_oneExternalProgramAndAList_theListIsKept();
    void load_externalProgramsInvalid_useNone_data();
    void load_externalProgramsInvalid_useNone();
    void load_logLevel_readsEveryLevel_data();
    void load_logLevel_readsEveryLevel();
    void load_corruptFile_backsUpAndUsesDefaults();
    void load_corruptFileKept_staysAndIsNotReplaced();
    void load_topLevelNotObject_isTreatedAsCorrupt();
    void load_unreadableFile_refusesToSave();
    void save_withoutLoad_isRefused();
    void save_keepsUnknownKeys();
    void save_createsMissingFolder();
    void save_unwritableLocation_fails();
    void load_viewerAndUiInvalidValues_useDefaults();
    void load_fontSize_checksRange_data();
    void load_fontSize_checksRange();
    void load_filenameFontSize_checksRange_data();
    void load_filenameFontSize_checksRange();
    void load_thumbnailSize_checksRange_data();
    void load_thumbnailSize_checksRange();
    void load_maxImageMegapixels_checksRange_data();
    void load_maxImageMegapixels_checksRange();
    void load_threadCount_checksRange_data();
    void load_threadCount_checksRange();
    void load_sortKey_readsEveryKey_data();
    void load_sortKey_readsEveryKey();
    void load_keyboardShortcuts_returnsObject();
    void load_theme_readsEveryTheme_data();
    void load_theme_readsEveryTheme();
    void load_readThreadCount_checksRange_data();
    void load_readThreadCount_checksRange();
    void load_thumbnailMemoryLimit_checksRange_data();
    void load_thumbnailMemoryLimit_checksRange();
    void load_pageMemoryLimit_checksRange_data();
    void load_pageMemoryLimit_checksRange();
    void load_decodeMemoryLimit_checksRange_data();
    void load_decodeMemoryLimit_checksRange();
    void load_archiveMemoryLimit_checksRange_data();
    void load_archiveMemoryLimit_checksRange();
    void load_preloadPages_checksRange_data();
    void load_preloadPages_checksRange();
    void load_fileOperationsAndNamesInvalidValues_useDefaults();
    void load_showDebugOverlayNotBool_usesDefault();
    void writeCrashDump_default_isOnAndWhatIsSetIsKept();
    void setters_thenSaveAndLoad_keepTheValues();
    void setters_valuesOutOfRange_areClamped();
    void getText_eachKind_asTheFileHasIt();
    void mouse_defaults_asThePlanHasThem();
    void mouse_setters_thenSaveAndLoad_keepTheValues();
    void clickLayout_eachLayout_savedAndLoaded_data();
    void clickLayout_eachLayout_savedAndLoaded();
    void clickLayout_switchOf1_0_readAsItIs();
    void arrowKeys_default_rightIsTheNextPage();
    void arrowKeys_eachSetting_savedAndLoaded_data();
    void arrowKeys_eachSetting_savedAndLoaded();
    void arrowKeys_unknownValue_usesTheDefault();
    void shrinkOnly_set_savedAndLoaded();
    void shrinkOnly_notABool_usesTheDefault();
    void pageBackground_each_savedAndLoaded_data();
    void pageBackground_each_savedAndLoaded();
    void pageBackground_upperCaseColour_readAsTheColour();
    void pageBackground_unknownValue_usesTheDefault();
    void autoRotation_each_savedAndLoaded_data();
    void autoRotation_each_savedAndLoaded();
    void autoRotation_unknownValue_usesTheDefault();
    void widePageRatio_set_savedInHundredthsInTheRange_data();
    void widePageRatio_set_savedInHundredthsInTheRange();
    void widePageRatio_outOfRangeInTheFile_theNearestBound_data();
    void widePageRatio_outOfRangeInTheFile_theNearestBound();
    void widePageRatio_notANumber_usesTheDefault();
    void previousFolderPage_each_savedAndLoaded_data();
    void previousFolderPage_each_savedAndLoaded();
    void previousFolderPage_unknownValue_usesTheDefault();
    void mouseAction_notOfTheModeOrUnknown_usesTheDefault();
    void mouseAction_globalAndAnimationActions_stayTheModes();
    void setMouseAction_actionOfAnotherMode_setsTheDefault();

private:
    QString SettingsPath() const { return dir_->filePath(QStringLiteral("settings.json")); }
    void WriteSettingsFile(const QByteArray& content) const;
    QJsonObject ReadSettingsFile() const;

    std::unique_ptr<QTemporaryDir> dir_;
};

void TestSettings::init()
{
    dir_ = std::make_unique<QTemporaryDir>();
    QVERIFY(dir_->isValid());
}

void TestSettings::WriteSettingsFile(const QByteArray& content) const
{
    QFile file(SettingsPath());
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write(content);
}

QJsonObject TestSettings::ReadSettingsFile() const
{
    QFile file(SettingsPath());
    if (!file.open(QIODevice::ReadOnly)) {
        return {};
    }
    return QJsonDocument::fromJson(file.readAll()).object();
}

void TestSettings::load_missingFile_languageAndFallbackEncodingByTheSystem()
{
    // docs/milestones/M33-interface-languages.md, 設計重點 2: a new settings
    // file is in the system's language, and its archives' names fall back
    // to the system's encoding; written down, they stay.
    Settings settings(SettingsPath());
    settings.Load();
    QCOMPARE(settings.GetLanguage(), QStringLiteral("system"));
    const FilenameDecoder::Encoding encoding =
        FallbackEncodingForSystem(QLocale::system().uiLanguages());
    QCOMPARE(settings.GetFallbackFilenameEncoding(), encoding);
    QVERIFY(settings.Save());
    const QJsonObject root = ReadSettingsFile();
    QCOMPARE(root.value(QStringLiteral("ui")).toObject().value(QStringLiteral("language")),
             QJsonValue(QStringLiteral("system")));
    QCOMPARE(root.value(QStringLiteral("archive"))
                 .toObject()
                 .value(QStringLiteral("fallback_filename_encoding")),
             QJsonValue(FilenameDecoder::NameOf(encoding)));
}

void TestSettings::load_existingFile_keepsItsLanguageAndFallbackEncoding()
{
    // A file saved before (1.7.0 wrote every key): as it was, whatever the
    // system's language.
    WriteSettingsFile(R"({
        "ui": { "language": "zh-TW" },
        "archive": { "fallback_filename_encoding": "cp932" }
    })");
    Settings settings(SettingsPath());
    settings.Load();
    QCOMPARE(settings.GetLanguage(), QStringLiteral("zh-TW"));
    QCOMPARE(settings.GetFallbackFilenameEncoding(), FilenameDecoder::Encoding::ShiftJis);
}

void TestSettings::load_languages_systemAndSimplifiedChineseAccepted()
{
    for (const QString& language : {QStringLiteral("system"), QStringLiteral("zh-CN"),
                                    QStringLiteral("zh-TW"), QStringLiteral("en")}) {
        WriteSettingsFile(
            QStringLiteral(R"({ "ui": { "language": "%1" } })").arg(language).toUtf8());
        Settings settings(SettingsPath());
        const Settings::LoadResult result = settings.Load();
        QVERIFY2(result.warnings.isEmpty(), qPrintable(language));
        QCOMPARE(settings.GetLanguage(), language);
    }
    // Japanese is not one (另行規劃): the default, told.
    WriteSettingsFile(R"({ "ui": { "language": "ja" } })");
    Settings settings(SettingsPath());
    const Settings::LoadResult result = settings.Load();
    QCOMPARE(result.warnings.size(), 1);
    QCOMPARE(settings.GetLanguage(), QStringLiteral("system"));
}

void TestSettings::showBookmarksBar_default_isHiddenAndWrittenBack()
{
    // docs/milestones/M18-bookmarks.md, 待確認問題 2: hidden at first, as
    // Chrome's (M18-08; shown in the first delivery).
    {
        Settings settings(SettingsPath());
        settings.Load();
        QVERIFY(!settings.GetShowBookmarksBar());
        settings.SetShowBookmarksBar(true);
        QString error;
        QVERIFY2(settings.Save(&error), qPrintable(error));
    }
    const QJsonObject ui = ReadSettingsFile().value(QStringLiteral("ui")).toObject();
    QCOMPARE(ui.value(QStringLiteral("show_bookmarks_bar")), QJsonValue(true));
    Settings settings(SettingsPath());
    settings.Load();
    QVERIFY(settings.GetShowBookmarksBar());
}

void TestSettings::setBarMode_eachBar_isSavedByItsName()
{
    // docs/milestones/M28-layout.md, 設計重點 1 (M28-01): ui.layout.<bar>,
    // "show" or "auto_hide", the preview and the reading modes' both.
    {
        Settings settings(SettingsPath());
        settings.Load();
        settings.SetBarMode(LayoutBar::Top, BarMode::AutoHide);
        QCOMPARE(settings.GetBarMode(LayoutBar::Top), BarMode::AutoHide);
        QCOMPARE(settings.GetBarMode(LayoutBar::Bottom), BarMode::Shown);
        QString error;
        QVERIFY2(settings.Save(&error), qPrintable(error));
    }
    const QJsonObject layout = ReadSettingsFile()
                                   .value(QStringLiteral("ui"))
                                   .toObject()
                                   .value(QStringLiteral("layout"))
                                   .toObject();
    QCOMPARE(layout.value(QStringLiteral("top_bar")), QJsonValue(QStringLiteral("auto_hide")));
    QCOMPARE(layout.value(QStringLiteral("bottom_bar")), QJsonValue(QStringLiteral("show")));
    Settings settings(SettingsPath());
    const Settings::LoadResult result = settings.Load();
    QVERIFY2(result.warnings.isEmpty(), qPrintable(result.warnings.join(QLatin1Char('\n'))));
    QCOMPARE(settings.GetBarMode(LayoutBar::Top), BarMode::AutoHide);
    QCOMPARE(settings.GetBarMode(LayoutBar::Bottom), BarMode::Shown);
}

void TestSettings::load_barModeInvalid_usesShown()
{
    // Not "show" or "auto_hide": shown, the default, with a warning.
    WriteSettingsFile(R"({ "ui": { "layout": { "top_bar": "hidden", "bottom_bar": 1 } } })");
    Settings settings(SettingsPath());
    const Settings::LoadResult result = settings.Load();
    QCOMPARE(result.warnings.size(), 2);
    for (const LayoutBar bar : {LayoutBar::Top, LayoutBar::Bottom}) {
        QCOMPARE(settings.GetBarMode(bar), BarMode::Shown);
    }
}

void TestSettings::load_version130AutoHide_layoutTakesItOver_data()
{
    // 1.3.0's auto-hide settings of the preview and the reading modes, true
    // or not (a value of another type, as 1.3.0 took it: the default, not
    // hidden): the layout's bars, either mode's hiding a bar hiding it
    // (設計重點 2).
    QTest::addColumn<QByteArray>("preview");
    QTest::addColumn<QByteArray>("reading");
    QTest::addColumn<BarMode>("top");
    QTest::addColumn<BarMode>("bottom");
    QTest::newRow("none") << QByteArray() << QByteArray() << BarMode::Shown << BarMode::Shown;
    QTest::newRow("both false") << QByteArray(R"("auto_hide_top_bar": false,
                                               "auto_hide_bottom_bar": false)")
                                << QByteArray(R"("auto_hide_top_bar": false,
                                               "auto_hide_bottom_bar": false)")
                                << BarMode::Shown << BarMode::Shown;
    QTest::newRow("preview top") << QByteArray(R"("auto_hide_top_bar": true)") << QByteArray()
                                 << BarMode::AutoHide << BarMode::Shown;
    QTest::newRow("reading bottom") << QByteArray() << QByteArray(R"("auto_hide_bottom_bar": true)")
                                    << BarMode::Shown << BarMode::AutoHide;
    QTest::newRow("preview top, reading top and bottom")
        << QByteArray(R"("auto_hide_top_bar": true, "auto_hide_bottom_bar": false)")
        << QByteArray(R"("auto_hide_top_bar": true, "auto_hide_bottom_bar": true)")
        << BarMode::AutoHide << BarMode::AutoHide;
    QTest::newRow("not booleans") << QByteArray(R"("auto_hide_top_bar": "true")")
                                  << QByteArray(R"("auto_hide_bottom_bar": 1)") << BarMode::Shown
                                  << BarMode::Shown;
}

void TestSettings::load_version130AutoHide_layoutTakesItOver()
{
    QFETCH(QByteArray, preview);
    QFETCH(QByteArray, reading);
    QFETCH(BarMode, top);
    QFETCH(BarMode, bottom);
    WriteSettingsFile(QStringLiteral(R"({ "viewer": { "preview_mode": { %1 },
                                          "reading_mode": { %2 } } })")
                          .arg(QString::fromUtf8(preview), QString::fromUtf8(reading))
                          .toUtf8());
    {
        Settings settings(SettingsPath());
        const Settings::LoadResult result = settings.Load();
        // 1.3.0's are not checked any more: no warnings for those not true.
        QVERIFY2(result.warnings.isEmpty(), qPrintable(result.warnings.join(QLatin1Char('\n'))));
        QCOMPARE(settings.GetBarMode(LayoutBar::Top), top);
        QCOMPARE(settings.GetBarMode(LayoutBar::Bottom), bottom);
        QString error;
        QVERIFY2(settings.Save(&error), qPrintable(error));
    }
    // 1.3.0's stay in the file as they were, as other keys not known.
    const QJsonObject viewer = ReadSettingsFile().value(QStringLiteral("viewer")).toObject();
    const QJsonObject written =
        QJsonDocument::fromJson(
            QStringLiteral(R"({ "preview_mode": { %1 }, "reading_mode": { %2 } })")
                .arg(QString::fromUtf8(preview), QString::fromUtf8(reading))
                .toUtf8())
            .object();
    for (const char* mode : {"preview_mode", "reading_mode"}) {
        const QJsonObject before = written.value(QLatin1String(mode)).toObject();
        const QJsonObject after = viewer.value(QLatin1String(mode)).toObject();
        for (auto it = before.constBegin(); it != before.constEnd(); ++it) {
            QCOMPARE(after.value(it.key()), it.value());
        }
    }
    Settings settings(SettingsPath());
    settings.Load();
    QCOMPARE(settings.GetBarMode(LayoutBar::Top), top);
    QCOMPARE(settings.GetBarMode(LayoutBar::Bottom), bottom);
}

void TestSettings::load_version130AutoHideWithLayoutSet_layoutKept()
{
    // The layout set (by 1.4.0 since): 1.3.0's not taken over again, a bar
    // shown again stays shown.
    WriteSettingsFile(R"({ "ui": { "layout": { "top_bar": "show" } },
        "viewer": { "preview_mode": { "auto_hide_top_bar": true, "auto_hide_bottom_bar": true },
                    "reading_mode": { "auto_hide_top_bar": true } } })");
    Settings settings(SettingsPath());
    settings.Load();
    QCOMPARE(settings.GetBarMode(LayoutBar::Top), BarMode::Shown);
    // The one not set yet, taken over.
    QCOMPARE(settings.GetBarMode(LayoutBar::Bottom), BarMode::AutoHide);
}

void TestSettings::setBarMode_leftBar_isSavedByItsName()
{
    // docs/milestones/M28.5-left-bar.md, 設計重點 2.4: ui.layout.left_bar,
    // "show" or "auto_hide" (the default), as the other bars.
    {
        Settings settings(SettingsPath());
        settings.Load();
        QCOMPARE(settings.GetBarMode(LayoutBar::Left), BarMode::AutoHide);
        settings.SetBarMode(LayoutBar::Left, BarMode::Shown);
        QCOMPARE(settings.GetBarMode(LayoutBar::Left), BarMode::Shown);
        QCOMPARE(settings.GetBarMode(LayoutBar::Top), BarMode::Shown);
        QCOMPARE(settings.GetBarMode(LayoutBar::Bottom), BarMode::Shown);
        QString error;
        QVERIFY2(settings.Save(&error), qPrintable(error));
    }
    const QJsonObject layout = ReadSettingsFile()
                                   .value(QStringLiteral("ui"))
                                   .toObject()
                                   .value(QStringLiteral("layout"))
                                   .toObject();
    QCOMPARE(layout.value(QStringLiteral("left_bar")), QJsonValue(QStringLiteral("show")));
    Settings settings(SettingsPath());
    const Settings::LoadResult result = settings.Load();
    QVERIFY2(result.warnings.isEmpty(), qPrintable(result.warnings.join(QLatin1Char('\n'))));
    QCOMPARE(settings.GetBarMode(LayoutBar::Left), BarMode::Shown);
    settings.SetBarMode(LayoutBar::Left, BarMode::AutoHide);
    QCOMPARE(settings.GetBarMode(LayoutBar::Left), BarMode::AutoHide);
}

void TestSettings::load_leftBarInvalid_usesAutoHide()
{
    // Not "show" or "auto_hide": auto-hidden, its default, with a warning.
    WriteSettingsFile(R"({ "ui": { "layout": { "left_bar": "hidden" } } })");
    Settings settings(SettingsPath());
    const Settings::LoadResult result = settings.Load();
    QCOMPARE(result.warnings.size(), 1);
    QCOMPARE(settings.GetBarMode(LayoutBar::Left), BarMode::AutoHide);
}

void TestSettings::setLeftPanel_values_areSavedAndReadBack()
{
    // 設計重點 3.11: ui.left_panel.pinned; .open, the panel open while pinned
    // ("folder_tree", or "" for none); .width in pixels (0: by the font),
    // clamped.
    {
        Settings settings(SettingsPath());
        settings.Load();
        settings.SetLeftPanelPinned(true);
        settings.SetOpenLeftPanel(LeftPanel::FolderTree);
        settings.SetLeftPanelWidth(260);
        QString error;
        QVERIFY2(settings.Save(&error), qPrintable(error));
    }
    const QJsonObject panel = ReadSettingsFile()
                                  .value(QStringLiteral("ui"))
                                  .toObject()
                                  .value(QStringLiteral("left_panel"))
                                  .toObject();
    QCOMPARE(panel.value(QStringLiteral("pinned")), QJsonValue(true));
    QCOMPARE(panel.value(QStringLiteral("open")), QJsonValue(QStringLiteral("folder_tree")));
    QCOMPARE(panel.value(QStringLiteral("width")), QJsonValue(260));
    Settings settings(SettingsPath());
    const Settings::LoadResult result = settings.Load();
    QVERIFY2(result.warnings.isEmpty(), qPrintable(result.warnings.join(QLatin1Char('\n'))));
    QVERIFY(settings.GetLeftPanelPinned());
    QCOMPARE(settings.GetOpenLeftPanel(), LeftPanel::FolderTree);
    QCOMPARE(settings.GetLeftPanelWidth(), 260);
    settings.SetOpenLeftPanel(LeftPanel::None);
    QCOMPARE(settings.GetOpenLeftPanel(), LeftPanel::None);
    settings.SetLeftPanelWidth(-10);
    QCOMPARE(settings.GetLeftPanelWidth(), 0);
    settings.SetLeftPanelWidth(Settings::kLargestLeftPanelWidth + 1);
    QCOMPARE(settings.GetLeftPanelWidth(), Settings::kLargestLeftPanelWidth);
}

void TestSettings::load_leftPanelInvalid_usesDefaults()
{
    // Each not one of its values: its default, with a warning.
    WriteSettingsFile(R"({ "ui": { "left_panel": { "pinned": "yes", "open": "bookmarks",
                                                   "width": -5 } } })");
    {
        Settings settings(SettingsPath());
        const Settings::LoadResult result = settings.Load();
        QCOMPARE(result.warnings.size(), 3);
        QVERIFY(!settings.GetLeftPanelPinned());
        QCOMPARE(settings.GetOpenLeftPanel(), LeftPanel::None);
        QCOMPARE(settings.GetLeftPanelWidth(), 0);
    }
    WriteSettingsFile(R"({ "ui": { "left_panel": { "width": 20000.5 } } })");
    Settings settings(SettingsPath());
    QCOMPARE(settings.Load().warnings.size(), 1);
    QCOMPARE(settings.GetLeftPanelWidth(), 0);
}

void TestSettings::load_missingFile_usesDefaults()
{
    Settings settings(SettingsPath());
    const Settings::LoadResult result = settings.Load();
    QVERIFY(!result.file_existed);
    QVERIFY(result.backup_file.isEmpty());
    QVERIFY(result.warnings.isEmpty());
    QCOMPARE(settings.GetLanguage(), QStringLiteral("system"));
    QVERIFY(settings.GetWindowGeometry().isEmpty());
    QCOMPARE(settings.GetLogLevel(), LogLevel::Info);
    QCOMPARE(settings.GetMaxLogFiles(), 10);
    QVERIFY(!settings.GetShowDebugOverlay());
    QCOMPARE(settings.GetFontSize(), 0);
    QCOMPARE(settings.GetTheme(), ThemePreference::Dark);
    QCOMPARE(settings.GetThumbnailSize(), 200);
    QVERIFY(settings.GetShowFilenames());
    QCOMPARE(settings.GetFilenameFontSize(), 0);  // the interface's
    QVERIFY(settings.GetSliderThumbnails());
    for (const LayoutBar bar : {LayoutBar::Top, LayoutBar::Bottom}) {
        QCOMPARE(settings.GetBarMode(bar), BarMode::Shown);  // M28
    }
    QCOMPARE(settings.GetBarMode(LayoutBar::Left), BarMode::AutoHide);  // M28.5
    QVERIFY(!settings.GetLeftPanelPinned());
    QCOMPARE(settings.GetOpenLeftPanel(), LeftPanel::None);
    QCOMPARE(settings.GetLeftPanelWidth(), 0);  // by the font
    QCOMPARE(settings.GetPreviewDisplayMode(), DisplayMode::FitWindow);
    QCOMPARE(settings.GetAtLastPage(), AtLastPage::NextFolder);
    QCOMPARE(settings.GetPreviewInterpolation(), Interpolation::Auto);
    QVERIFY(settings.GetPreviewAnimationAutoplay());  // M12
    QVERIFY(settings.GetPreviewAnimationLoop());
    QCOMPARE(settings.GetPreviewAnimationSpeed(), 1.0);
    QCOMPARE(settings.GetPreviewAnimationFramesAtOnce(), 0);  // automatic (M12-06)
    QVERIFY(settings.GetPreviewAnimationStopWhenTooSlow());   // M12-08
    QCOMPARE(settings.GetPreviewAnimationDoublePage(), DoublePageAnimation::PlayBoth);  // M13
    QCOMPARE(settings.GetReadingDirection(), ReadingDirection::RightToLeft);
    QVERIFY(!settings.GetShrinkOnly());                        // M27
    QCOMPARE(settings.GetPageBackground(), PageBackground{});  // the theme's
    QCOMPARE(settings.GetAutoRotation(), AutoRotation::None);
    QCOMPARE(settings.GetPreviousFolderPage(), PreviousFolderPage::FirstPage);  // M27-01
    QVERIFY(!settings.GetDoublePage());                                         // M13
    QVERIFY(settings.GetDoublePageFirstPageSingle());
    QVERIFY(settings.GetDoublePageWidePageSingle());
    QCOMPARE(settings.GetDoublePageWidePageRatio(), 1.0);  // M27
    QCOMPARE(settings.GetPreviewCustomScale(), 100);       // M14
    QCOMPARE(settings.GetReadingWidthPercent(), 100);
    QVERIFY(!settings.GetReadingOriginalSize());  // M14-01
    QCOMPARE(settings.GetReadingMaxWidth(), 0);
    QCOMPARE(settings.GetReadingPageGap(), 0);
    QVERIFY(settings.GetReadingSmoothScrolling());
    QCOMPARE(settings.GetOpenImageMode(), ViewMode::Preview);   // M14-08
    QCOMPARE(settings.GetOpenFolderMode(), ViewMode::Preview);  // M14-07
    QVERIFY(!settings.GetPreviewWheelZooms());                  // it turns the pages
    QVERIFY(settings.GetPreviewClickToTurn());
    QCOMPARE(settings.GetMaxImageMegapixels(), 100);
    QCOMPARE(settings.GetThreadCount(), 0);
    QCOMPARE(settings.GetReadThreadCount(), 2);
    QCOMPARE(settings.GetDecodeMemoryLimitMb(), 128);     // M18.5
    QCOMPARE(settings.GetThumbnailMemoryLimitMb(), 128);  // 256 until M8
    QCOMPARE(settings.GetPageMemoryLimitMb(), 256);
    QCOMPARE(settings.GetArchiveMemoryLimitMb(), 256);  // M18.5
    QCOMPARE(settings.GetPreloadPages(), 3);
    QVERIFY(settings.GetConfirmMoveToTrash());
    QVERIFY(settings.GetUseTrash());
    QVERIFY(settings.GetExternalPrograms().isEmpty());  // the system's (M30: a list)
    QCOMPARE(settings.GetSortOptions(), SortOptions{});
    QVERIFY(settings.GetLastLocation().host.isEmpty());
    QVERIFY(settings.GetKeyboardShortcuts().isEmpty());
    QVERIFY(!settings.GetShowHiddenItems());  // M29
    QCOMPARE(settings.GetSearchOptions(), SearchOptions{});
    QVERIFY(!settings.GetSearchOptions().exclude_folders_without_images);  // M29-01
    QVERIFY(!settings.GetShowSearchConditions());
    QCOMPARE(settings.GetSearchLevels(), 5);
    QCOMPARE(settings.GetSearchGrouping(), (SearchGrouping{true, false}));
    QCOMPARE(settings.GetReadingHistoryLimit(), 200);              // M30
    QCOMPARE(settings.GetStartupOpen(), StartupOpen::LastFolder);  // as before M30
    QCOMPARE(settings.GetLastView(), LastView{});
}

void TestSettings::save_thenLoad_keepsValues()
{
    const QByteArray geometry("\x01\x00\xd9\xd0 binary", 12);
    {
        Settings settings(SettingsPath());
        settings.Load();
        settings.SetLanguage(QStringLiteral("en"));
        settings.SetWindowGeometry(geometry);
        settings.SetSortOptions(SortOptions{SortKey::Modified, true, false});
        settings.SetShowHiddenItems(true);
        settings.SetSearchOptions(SearchOptions{true, SearchKind::FoldersAndArchives, true});
        settings.SetShowSearchConditions(true);
        settings.SetSearchLevels(8);
        settings.SetSearchGrouping(SearchGrouping{false, true});
        settings.SetReadingHistoryLimit(500);
        settings.SetLastLocation(VfsPath{QStringLiteral("D:/漫畫/作品A"), QString()});
        QString error;
        QVERIFY2(settings.Save(&error), qPrintable(error));
    }
    Settings settings(SettingsPath());
    const Settings::LoadResult result = settings.Load();
    QVERIFY(result.file_existed);
    QVERIFY2(result.warnings.isEmpty(), qPrintable(result.warnings.join(QLatin1Char('\n'))));
    QCOMPARE(settings.GetLanguage(), QStringLiteral("en"));
    QCOMPARE(settings.GetWindowGeometry(), geometry);
    QCOMPARE(settings.GetSortOptions(), (SortOptions{SortKey::Modified, true, false}));
    QVERIFY(settings.GetShowHiddenItems());
    QCOMPARE(settings.GetSearchOptions(),
             (SearchOptions{true, SearchKind::FoldersAndArchives, true}));
    QVERIFY(settings.GetShowSearchConditions());
    QCOMPARE(settings.GetSearchLevels(), 8);
    QCOMPARE(settings.GetSearchGrouping(), (SearchGrouping{false, true}));
    QCOMPARE(settings.GetReadingHistoryLimit(), 500);
    QCOMPARE(settings.GetLastLocation(), (VfsPath{QStringLiteral("D:/漫畫/作品A"), QString()}));
}

void TestSettings::setAtLastPage_eachValue_isSavedByItsName_data()
{
    QTest::addColumn<int>("value");
    QTest::addColumn<QString>("name");
    QTest::newRow("next folder") << int(AtLastPage::NextFolder) << QStringLiteral("next_folder");
    QTest::newRow("first page") << int(AtLastPage::FirstPage) << QStringLiteral("first_page");
    QTest::newRow("stay") << int(AtLastPage::Stay) << QStringLiteral("stay");
}

void TestSettings::setAtLastPage_eachValue_isSavedByItsName()
{
    // viewer.preview_mode.at_last_page (M7-03), named as in project_plan.
    QFETCH(int, value);
    QFETCH(QString, name);
    {
        Settings settings(SettingsPath());
        settings.Load();
        settings.SetAtLastPage(static_cast<AtLastPage>(value));
        QVERIFY(settings.Save());
    }
    const QJsonObject preview = ReadSettingsFile()
                                    .value(QStringLiteral("viewer"))
                                    .toObject()
                                    .value(QStringLiteral("preview_mode"))
                                    .toObject();
    QCOMPARE(preview.value(QStringLiteral("at_last_page")).toString(), name);
    Settings settings(SettingsPath());
    settings.Load();
    QCOMPARE(settings.GetAtLastPage(), static_cast<AtLastPage>(value));
}

void TestSettings::setPreviewInterpolation_eachValue_isSavedByItsName_data()
{
    QTest::addColumn<int>("value");
    QTest::addColumn<QString>("name");
    QTest::newRow("auto") << int(Interpolation::Auto) << QStringLiteral("auto");
    QTest::newRow("nearest") << int(Interpolation::NearestNeighbor) << QStringLiteral("nearest");
    QTest::newRow("bilinear") << int(Interpolation::Bilinear) << QStringLiteral("bilinear");
    QTest::newRow("bicubic") << int(Interpolation::Bicubic) << QStringLiteral("bicubic");
    QTest::newRow("lanczos") << int(Interpolation::Lanczos) << QStringLiteral("lanczos");
}

void TestSettings::setPreviewInterpolation_eachValue_isSavedByItsName()
{
    // viewer.preview_mode.interpolation (M11), named as in project_plan.
    QFETCH(int, value);
    QFETCH(QString, name);
    {
        Settings settings(SettingsPath());
        settings.Load();
        settings.SetPreviewInterpolation(static_cast<Interpolation>(value));
        QVERIFY(settings.Save());
    }
    const QJsonObject preview = ReadSettingsFile()
                                    .value(QStringLiteral("viewer"))
                                    .toObject()
                                    .value(QStringLiteral("preview_mode"))
                                    .toObject();
    QCOMPARE(preview.value(QStringLiteral("interpolation")).toString(), name);
    Settings settings(SettingsPath());
    const Settings::LoadResult result = settings.Load();
    QVERIFY2(result.warnings.isEmpty(), qPrintable(result.warnings.join(QLatin1Char('\n'))));
    QCOMPARE(settings.GetPreviewInterpolation(), static_cast<Interpolation>(value));
}

void TestSettings::setPreviewAnimation_values_areSavedAndReadBack()
{
    // viewer.preview_mode.animation_autoplay, animation_loop and
    // animation_speed (M12), named as in project_plan.
    {
        Settings settings(SettingsPath());
        settings.Load();
        settings.SetPreviewAnimationAutoplay(false);
        settings.SetPreviewAnimationLoop(false);
        settings.SetPreviewAnimationSpeed(1.5);
        QVERIFY(settings.Save());
    }
    const QJsonObject preview = ReadSettingsFile()
                                    .value(QStringLiteral("viewer"))
                                    .toObject()
                                    .value(QStringLiteral("preview_mode"))
                                    .toObject();
    QCOMPARE(preview.value(QStringLiteral("animation_autoplay")), QJsonValue(false));
    QCOMPARE(preview.value(QStringLiteral("animation_loop")), QJsonValue(false));
    QCOMPARE(preview.value(QStringLiteral("animation_speed")).toDouble(), 1.5);
    Settings settings(SettingsPath());
    settings.Load();
    QVERIFY(!settings.GetPreviewAnimationAutoplay());
    QVERIFY(!settings.GetPreviewAnimationLoop());
    QCOMPARE(settings.GetPreviewAnimationSpeed(), 1.5);
}

void TestSettings::load_animationSpeedNotOneOfTheSpeeds_usesOne_data()
{
    QTest::addColumn<QByteArray>("json");
    QTest::newRow("3") << QByteArray(
        R"({ "viewer": { "preview_mode": { "animation_speed": 3 } } })");
    QTest::newRow("0") << QByteArray(
        R"({ "viewer": { "preview_mode": { "animation_speed": 0 } } })");
    QTest::newRow("4, a speed before M12-01")
        << QByteArray(R"({ "viewer": { "preview_mode": { "animation_speed": 4 } } })");
    QTest::newRow("text") << QByteArray(
        R"({ "viewer": { "preview_mode": { "animation_speed": "2" } } })");
}

void TestSettings::load_animationSpeedNotOneOfTheSpeeds_usesOne()
{
    QFETCH(QByteArray, json);
    WriteSettingsFile(json.constData());
    Settings settings(SettingsPath());
    const Settings::LoadResult result = settings.Load();
    QCOMPARE(settings.GetPreviewAnimationSpeed(), 1.0);
    QCOMPARE(result.warnings.size(), 1);
    QVERIFY2(result.warnings.constFirst().contains(
                 QStringLiteral("viewer.preview_mode.animation_speed")),
             qPrintable(result.warnings.constFirst()));
}

void TestSettings::setPreviewAnimationFramesAtOnce_values_areSavedAndReadBack()
{
    // viewer.preview_mode.animation_frames_at_once (M12-06): 0 for automatic,
    // up to 8; beyond, the nearest.
    {
        Settings settings(SettingsPath());
        settings.Load();
        settings.SetPreviewAnimationFramesAtOnce(3);
        QVERIFY(settings.Save());
    }
    const QJsonObject preview = ReadSettingsFile()
                                    .value(QStringLiteral("viewer"))
                                    .toObject()
                                    .value(QStringLiteral("preview_mode"))
                                    .toObject();
    QCOMPARE(preview.value(QStringLiteral("animation_frames_at_once")).toInt(), 3);
    Settings settings(SettingsPath());
    settings.Load();
    QCOMPARE(settings.GetPreviewAnimationFramesAtOnce(), 3);
    settings.SetPreviewAnimationFramesAtOnce(20);
    QCOMPARE(settings.GetPreviewAnimationFramesAtOnce(), 8);
    settings.SetPreviewAnimationFramesAtOnce(-1);
    QCOMPARE(settings.GetPreviewAnimationFramesAtOnce(), 0);
}

void TestSettings::load_animationFramesAtOnce_checksRange_data()
{
    QTest::addColumn<QByteArray>("json");
    QTest::addColumn<int>("expected");
    QTest::addColumn<bool>("warned");
    const auto row = [](const char* name, const char* value, int expected, bool warned) {
        QTest::newRow(name) << QByteArray(R"({ "viewer": { "preview_mode": { )"
                                          R"("animation_frames_at_once": )") +
                                   value + " } } }"
                            << expected << warned;
    };
    row("automatic", "0", 0, false);
    row("1", "1", 1, false);
    row("8", "8", 8, false);
    row("5, between the steps", "5", 5, false);
    row("9", "9", 0, true);
    row("-1", "-1", 0, true);
    row("2.5", "2.5", 0, true);
    row("text", R"("4")", 0, true);
}

void TestSettings::load_animationFramesAtOnce_checksRange()
{
    QFETCH(QByteArray, json);
    QFETCH(int, expected);
    QFETCH(bool, warned);
    WriteSettingsFile(json.constData());
    Settings settings(SettingsPath());
    const Settings::LoadResult result = settings.Load();
    QCOMPARE(settings.GetPreviewAnimationFramesAtOnce(), expected);
    QCOMPARE(result.warnings.size(), warned ? 1 : 0);
    if (warned) {
        QVERIFY2(result.warnings.constFirst().contains(
                     QStringLiteral("viewer.preview_mode.animation_frames_at_once")),
                 qPrintable(result.warnings.constFirst()));
    }
}

void TestSettings::setPreviewAnimationStopWhenTooSlow_values_areSavedAndReadBack()
{
    // viewer.preview_mode.animation_too_slow (M12-08): "stop", the default, or
    // "play".
    {
        Settings settings(SettingsPath());
        settings.Load();
        settings.SetPreviewAnimationStopWhenTooSlow(false);
        QVERIFY(settings.Save());
    }
    const QJsonObject preview = ReadSettingsFile()
                                    .value(QStringLiteral("viewer"))
                                    .toObject()
                                    .value(QStringLiteral("preview_mode"))
                                    .toObject();
    QCOMPARE(preview.value(QStringLiteral("animation_too_slow")).toString(),
             QStringLiteral("play"));
    Settings settings(SettingsPath());
    settings.Load();
    QVERIFY(!settings.GetPreviewAnimationStopWhenTooSlow());
    settings.SetPreviewAnimationStopWhenTooSlow(true);
    QVERIFY(settings.GetPreviewAnimationStopWhenTooSlow());
}

void TestSettings::load_animationTooSlowNotStopOrPlay_stops()
{
    WriteSettingsFile(R"({ "viewer": { "preview_mode": { "animation_too_slow": "skip" } } })");
    Settings settings(SettingsPath());
    const Settings::LoadResult result = settings.Load();
    QVERIFY(settings.GetPreviewAnimationStopWhenTooSlow());
    QCOMPARE(result.warnings.size(), 1);
    QVERIFY2(result.warnings.constFirst().contains(
                 QStringLiteral("viewer.preview_mode.animation_too_slow")),
             qPrintable(result.warnings.constFirst()));
}

void TestSettings::setPreviewAnimationDoublePage_eachValue_isSavedByItsName_data()
{
    QTest::addColumn<int>("value");
    QTest::addColumn<QString>("name");
    QTest::newRow("play both") << static_cast<int>(DoublePageAnimation::PlayBoth)
                               << QStringLiteral("play_both");
    QTest::newRow("in order") << static_cast<int>(DoublePageAnimation::InOrder)
                              << QStringLiteral("in_order");
    QTest::newRow("single") << static_cast<int>(DoublePageAnimation::Single)
                            << QStringLiteral("single");
}

void TestSettings::setPreviewAnimationDoublePage_eachValue_isSavedByItsName()
{
    // viewer.preview_mode.animation_double_page (M13), named as in
    // project_plan.
    QFETCH(int, value);
    QFETCH(QString, name);
    {
        Settings settings(SettingsPath());
        settings.Load();
        settings.SetPreviewAnimationDoublePage(static_cast<DoublePageAnimation>(value));
        QVERIFY(settings.Save());
    }
    const QJsonObject preview = ReadSettingsFile()
                                    .value(QStringLiteral("viewer"))
                                    .toObject()
                                    .value(QStringLiteral("preview_mode"))
                                    .toObject();
    QCOMPARE(preview.value(QStringLiteral("animation_double_page")).toString(), name);
    Settings settings(SettingsPath());
    const Settings::LoadResult result = settings.Load();
    QVERIFY2(result.warnings.isEmpty(), qPrintable(result.warnings.join(QLatin1Char('\n'))));
    QCOMPARE(settings.GetPreviewAnimationDoublePage(), static_cast<DoublePageAnimation>(value));
}

void TestSettings::setDoublePage_values_areSavedAndReadBack()
{
    // viewer.double_page (M13): enabled, first_page_single and
    // wide_page_single, named as in project_plan.
    {
        Settings settings(SettingsPath());
        settings.Load();
        settings.SetDoublePage(true);
        settings.SetDoublePageFirstPageSingle(false);
        settings.SetDoublePageWidePageSingle(false);
        QVERIFY(settings.Save());
    }
    const QJsonObject double_page = ReadSettingsFile()
                                        .value(QStringLiteral("viewer"))
                                        .toObject()
                                        .value(QStringLiteral("double_page"))
                                        .toObject();
    QCOMPARE(double_page.value(QStringLiteral("enabled")), QJsonValue(true));
    QCOMPARE(double_page.value(QStringLiteral("first_page_single")), QJsonValue(false));
    QCOMPARE(double_page.value(QStringLiteral("wide_page_single")), QJsonValue(false));
    Settings settings(SettingsPath());
    settings.Load();
    QVERIFY(settings.GetDoublePage());
    QVERIFY(!settings.GetDoublePageFirstPageSingle());
    QVERIFY(!settings.GetDoublePageWidePageSingle());
    settings.SetDoublePage(false);
    QVERIFY(!settings.GetDoublePage());
}

void TestSettings::setPreviewDisplayMode_customScale_isSavedByItsName()
{
    // The fifth display mode (M14), named as in project_plan.
    {
        Settings settings(SettingsPath());
        settings.Load();
        settings.SetPreviewDisplayMode(DisplayMode::CustomScale);
        QVERIFY(settings.Save());
    }
    QCOMPARE(ReadSettingsFile()
                 .value(QStringLiteral("viewer"))
                 .toObject()
                 .value(QStringLiteral("preview_mode"))
                 .toObject()
                 .value(QStringLiteral("display_mode"))
                 .toString(),
             QStringLiteral("custom_scale"));
    Settings settings(SettingsPath());
    const Settings::LoadResult result = settings.Load();
    QVERIFY(result.warnings.isEmpty());
    QCOMPARE(settings.GetPreviewDisplayMode(), DisplayMode::CustomScale);
}

void TestSettings::setReadingMode_values_areSavedAndReadBack()
{
    // viewer.reading_mode and viewer.preview_mode.custom_scale (M14), named
    // as in project_plan.
    {
        Settings settings(SettingsPath());
        settings.Load();
        settings.SetPreviewCustomScale(150);
        settings.SetReadingWidthPercent(80);
        settings.SetReadingOriginalSize(true);
        settings.SetReadingMaxWidth(1600);
        settings.SetReadingPageGap(8);
        settings.SetReadingSmoothScrolling(false);
        QVERIFY(settings.Save());
    }
    const QJsonObject viewer = ReadSettingsFile().value(QStringLiteral("viewer")).toObject();
    QCOMPARE(viewer.value(QStringLiteral("preview_mode"))
                 .toObject()
                 .value(QStringLiteral("custom_scale")),
             QJsonValue(150));
    const QJsonObject reading = viewer.value(QStringLiteral("reading_mode")).toObject();
    QCOMPARE(reading.value(QStringLiteral("max_width_percent")), QJsonValue(80));
    QCOMPARE(reading.value(QStringLiteral("width_mode")),
             QJsonValue(QStringLiteral("original_size")));
    QCOMPARE(reading.value(QStringLiteral("max_width_px")), QJsonValue(1600));
    QCOMPARE(reading.value(QStringLiteral("page_gap")), QJsonValue(8));
    QCOMPARE(reading.value(QStringLiteral("smooth_scrolling")), QJsonValue(false));

    Settings settings(SettingsPath());
    settings.Load();
    QCOMPARE(settings.GetPreviewCustomScale(), 150);
    QCOMPARE(settings.GetReadingWidthPercent(), 80);
    QVERIFY(settings.GetReadingOriginalSize());
    QCOMPARE(settings.GetReadingMaxWidth(), 1600);
    QCOMPARE(settings.GetReadingPageGap(), 8);
    QVERIFY(!settings.GetReadingSmoothScrolling());
}

void TestSettings::setReadingMode_valuesOutOfRange_areClamped()
{
    Settings settings(SettingsPath());
    settings.Load();
    settings.SetPreviewCustomScale(5);
    QCOMPARE(settings.GetPreviewCustomScale(), 10);
    settings.SetPreviewCustomScale(900);
    QCOMPARE(settings.GetPreviewCustomScale(), 800);
    settings.SetReadingWidthPercent(5);
    QCOMPARE(settings.GetReadingWidthPercent(), 20);
    settings.SetReadingWidthPercent(150);  // M14-01: up to 400
    QCOMPARE(settings.GetReadingWidthPercent(), 150);
    settings.SetReadingWidthPercent(500);
    QCOMPARE(settings.GetReadingWidthPercent(), 400);
    // No limit at 0 and below; else at least 100 and at most 20000.
    settings.SetReadingMaxWidth(-5);
    QCOMPARE(settings.GetReadingMaxWidth(), 0);
    settings.SetReadingMaxWidth(50);
    QCOMPARE(settings.GetReadingMaxWidth(), 100);
    settings.SetReadingMaxWidth(30000);
    QCOMPARE(settings.GetReadingMaxWidth(), 20000);
    settings.SetReadingPageGap(-1);
    QCOMPARE(settings.GetReadingPageGap(), 0);
    settings.SetReadingPageGap(500);
    QCOMPARE(settings.GetReadingPageGap(), 100);
}

void TestSettings::load_readingModeInvalidValues_useDefaults()
{
    WriteSettingsFile(R"({ "viewer": {
        "preview_mode": { "custom_scale": 5 },
        "reading_mode": { "max_width_percent": 500, "width_mode": "actual", "max_width_px": 50,
                          "page_gap": 2.5,
                          "smooth_scrolling": "yes",
                          "auto_hide_top_bar": null, "auto_hide_bottom_bar": "true" } } })");
    Settings settings(SettingsPath());
    const Settings::LoadResult result = settings.Load();

    QCOMPARE(result.warnings.size(), 6);  // 1.3.0's control bars are not checked (M28)
    QCOMPARE(settings.GetPreviewCustomScale(), 100);
    QCOMPARE(settings.GetReadingWidthPercent(), 100);
    QVERIFY(!settings.GetReadingOriginalSize());
    QCOMPARE(settings.GetReadingMaxWidth(), 0);
    QCOMPARE(settings.GetReadingPageGap(), 0);
    QVERIFY(settings.GetReadingSmoothScrolling());
    // Not true: the view layout does not take them over (M28).
    QCOMPARE(settings.GetBarMode(LayoutBar::Top), BarMode::Shown);
    QCOMPARE(settings.GetBarMode(LayoutBar::Bottom), BarMode::Shown);
}

void TestSettings::setOpenImageMode_values_areSavedAndReadBack()
{
    // viewer.open_image_mode (M14-08): the preview or the reading mode; the
    // thumbnails are not a mode to show an image in, taken for the preview.
    {
        Settings settings(SettingsPath());
        settings.Load();
        settings.SetOpenImageMode(ViewMode::Reading);
        QVERIFY(settings.Save());
    }
    const QJsonObject viewer = ReadSettingsFile().value(QStringLiteral("viewer")).toObject();
    QCOMPARE(viewer.value(QStringLiteral("open_image_mode")),
             QJsonValue(QStringLiteral("reading")));
    Settings settings(SettingsPath());
    settings.Load();
    QCOMPARE(settings.GetOpenImageMode(), ViewMode::Reading);
    settings.SetOpenImageMode(ViewMode::Thumbnail);
    QCOMPARE(settings.GetOpenImageMode(), ViewMode::Preview);
}

void TestSettings::setOpenFolderMode_values_areSavedAndReadBack()
{
    // viewer.open_folder_mode (M14-07): any of the three modes.
    for (const auto& [mode, name] :
         {std::pair{ViewMode::Thumbnail, "thumbnail"}, std::pair{ViewMode::Reading, "reading"}}) {
        {
            Settings settings(SettingsPath());
            settings.Load();
            settings.SetOpenFolderMode(mode);
            QVERIFY(settings.Save());
        }
        const QJsonObject viewer = ReadSettingsFile().value(QStringLiteral("viewer")).toObject();
        QCOMPARE(viewer.value(QStringLiteral("open_folder_mode")),
                 QJsonValue(QString::fromLatin1(name)));
        Settings settings(SettingsPath());
        settings.Load();
        QCOMPARE(settings.GetOpenFolderMode(), mode);
    }
}

void TestSettings::load_openFolderModeInvalid_usesThePreview()
{
    WriteSettingsFile(R"({ "viewer": { "open_folder_mode": "shelf" } })");
    Settings settings(SettingsPath());
    const Settings::LoadResult result = settings.Load();
    QCOMPARE(result.warnings.size(), 1);
    QCOMPARE(settings.GetOpenFolderMode(), ViewMode::Preview);
}

void TestSettings::load_openImagesOfBefore_takenOverAndDropped()
{
    // viewer.reading_mode.open_images (true: the reading mode) became
    // viewer.open_image_mode (M14-08): taken over, and not written again
    // (code review). One already set wins.
    WriteSettingsFile(R"({ "viewer": { "reading_mode": { "open_images": true } } })");
    {
        Settings settings(SettingsPath());
        const Settings::LoadResult result = settings.Load();
        QVERIFY(result.warnings.isEmpty());
        QCOMPARE(settings.GetOpenImageMode(), ViewMode::Reading);
        QVERIFY(settings.Save());
    }
    const QJsonObject viewer = ReadSettingsFile().value(QStringLiteral("viewer")).toObject();
    QVERIFY(!viewer.value(QStringLiteral("reading_mode"))
                 .toObject()
                 .contains(QStringLiteral("open_images")));
    QCOMPARE(viewer.value(QStringLiteral("open_image_mode")),
             QJsonValue(QStringLiteral("reading")));

    WriteSettingsFile(R"({ "viewer": { "open_image_mode": "preview",
                                       "reading_mode": { "open_images": true } } })");
    Settings settings(SettingsPath());
    settings.Load();
    QCOMPARE(settings.GetOpenImageMode(), ViewMode::Preview);
}

void TestSettings::load_openImageModeInvalid_usesThePreview()
{
    WriteSettingsFile(R"({ "viewer": { "open_image_mode": "thumbnail" } })");
    Settings settings(SettingsPath());
    const Settings::LoadResult result = settings.Load();
    QCOMPARE(result.warnings.size(), 1);
    QCOMPARE(settings.GetOpenImageMode(), ViewMode::Preview);
}

void TestSettings::load_doublePageInvalidValues_useDefaults()
{
    WriteSettingsFile(R"({ "viewer": {
        "double_page": { "enabled": "yes", "first_page_single": 0, "wide_page_single": "no" },
        "preview_mode": { "animation_double_page": "both" }
    } })");
    Settings settings(SettingsPath());
    const Settings::LoadResult result = settings.Load();
    QVERIFY(!settings.GetDoublePage());
    QVERIFY(settings.GetDoublePageFirstPageSingle());
    QVERIFY(settings.GetDoublePageWidePageSingle());
    QCOMPARE(settings.GetPreviewAnimationDoublePage(), DoublePageAnimation::PlayBoth);
    QCOMPARE(result.warnings.size(), 4);
    const QString warnings = result.warnings.join(QLatin1Char('\n'));
    for (const char* path :
         {"viewer.double_page.enabled", "viewer.double_page.first_page_single",
          "viewer.double_page.wide_page_single", "viewer.preview_mode.animation_double_page"}) {
        QVERIFY2(warnings.contains(QLatin1String(path)), qPrintable(warnings));
    }
}

void TestSettings::stepAnimationSpeed_steps_goThroughTheSpeedsAndStopAtTheEnds()
{
    // ] and [ (docs/milestones/M12-animation.md, 播放速度): from 0.25 to 2.5,
    // a quarter apart (M12-01).
    QCOMPARE(kAnimationSpeeds.size(), std::size_t{10});
    for (std::size_t i = 0; i < kAnimationSpeeds.size(); ++i) {
        QCOMPARE(kAnimationSpeeds.at(i), 0.25 * static_cast<double>(i + 1));
    }
    QCOMPARE(StepAnimationSpeed(1.0, 1), 1.25);
    QCOMPARE(StepAnimationSpeed(1.0, -1), 0.75);
    QCOMPARE(StepAnimationSpeed(2.25, 1), 2.5);
    QCOMPARE(StepAnimationSpeed(2.5, 1), 2.5);
    QCOMPARE(StepAnimationSpeed(0.25, -1), 0.25);
    QCOMPARE(StepAnimationSpeed(1.1, 1), 1.25);  // between two: the next one up
    QCOMPARE(StepAnimationSpeed(1.1, -1), 1.0);
}

void TestSettings::load_previewInterpolationInvalid_usesAuto()
{
    WriteSettingsFile(R"({ "viewer": { "preview_mode": { "interpolation": "cubic" } } })");
    Settings settings(SettingsPath());
    const Settings::LoadResult result = settings.Load();
    QCOMPARE(settings.GetPreviewInterpolation(), Interpolation::Auto);
    QCOMPARE(result.warnings.size(), 1);
    QVERIFY2(
        result.warnings.constFirst().contains(QStringLiteral("viewer.preview_mode.interpolation")),
        qPrintable(result.warnings.constFirst()));
}

void TestSettings::save_writesEveryKnownKey()
{
    Settings settings(SettingsPath());
    settings.Load();
    QVERIFY(settings.Save());

    const QJsonObject root = ReadSettingsFile();
    const QJsonObject ui = root.value(QStringLiteral("ui")).toObject();
    const QJsonObject diagnostics = root.value(QStringLiteral("diagnostics")).toObject();
    QCOMPARE(ui.value(QStringLiteral("language")).toString(), QStringLiteral("system"));
    QVERIFY(ui.contains(QStringLiteral("window_geometry")));
    QCOMPARE(diagnostics.value(QStringLiteral("log_level")).toString(), QStringLiteral("info"));
    QCOMPARE(diagnostics.value(QStringLiteral("max_log_files")).toInt(), 10);
    QCOMPARE(diagnostics.value(QStringLiteral("show_debug_overlay")), QJsonValue(false));
    QCOMPARE(ui.value(QStringLiteral("font_size")).toInt(-1), 0);
    QCOMPARE(ui.value(QStringLiteral("theme")).toString(), QStringLiteral("dark"));
    const QJsonObject layout = ui.value(QStringLiteral("layout")).toObject();
    for (const char* bar : {"top_bar", "bottom_bar"}) {
        QCOMPARE(layout.value(QLatin1String(bar)), QJsonValue(QStringLiteral("show")));
    }
    const QJsonObject viewer = root.value(QStringLiteral("viewer")).toObject();
    QCOMPARE(viewer.value(QStringLiteral("show_hidden_items")), QJsonValue(false));
    const QJsonObject search = viewer.value(QStringLiteral("search")).toObject();
    QCOMPARE(search.value(QStringLiteral("subfolders")), QJsonValue(false));
    QCOMPARE(search.value(QStringLiteral("kind")).toString(), QStringLiteral("all"));
    QCOMPARE(search.value(QStringLiteral("exclude_folders_without_images")), QJsonValue(false));
    QCOMPARE(search.value(QStringLiteral("show_conditions")), QJsonValue(false));
    QCOMPARE(search.value(QStringLiteral("levels")).toInt(), 5);
    QCOMPARE(search.value(QStringLiteral("group_by_folder")), QJsonValue(true));
    QCOMPARE(search.value(QStringLiteral("group_descending")), QJsonValue(false));
    const QJsonObject sort = viewer.value(QStringLiteral("sort")).toObject();
    QCOMPARE(sort.value(QStringLiteral("key")).toString(), QStringLiteral("name"));
    QCOMPARE(sort.value(QStringLiteral("descending")), QJsonValue(false));
    QCOMPARE(sort.value(QStringLiteral("natural")), QJsonValue(true));
    const QJsonObject history = viewer.value(QStringLiteral("reading_history")).toObject();
    QCOMPARE(history.value(QStringLiteral("max_entries")).toInt(), 200);  // M30
    QCOMPARE(viewer.value(QStringLiteral("startup")).toString(), QStringLiteral("last_folder"));
    const QJsonObject last = viewer.value(QStringLiteral("last_location")).toObject();
    QCOMPARE(last.value(QStringLiteral("host")), QJsonValue(QString()));
    QCOMPARE(last.value(QStringLiteral("inner")), QJsonValue(QString()));
    QCOMPARE(last.value(QStringLiteral("mode")).toString(), QStringLiteral("thumbnail"));  // M30
    QCOMPARE(last.value(QStringLiteral("page_name")), QJsonValue(QString()));
    QCOMPARE(last.value(QStringLiteral("page_index")).toInt(-1), 0);
    QCOMPARE(last.value(QStringLiteral("selected")), QJsonValue(QString()));
    const QJsonObject thumbnails = viewer.value(QStringLiteral("thumbnail_mode")).toObject();
    QCOMPARE(thumbnails.value(QStringLiteral("thumbnail_size")).toInt(), 200);
    QCOMPARE(thumbnails.value(QStringLiteral("filename_font_size")).toInt(-1), 0);
    QCOMPARE(thumbnails.value(QStringLiteral("show_filenames")), QJsonValue(true));
    const QJsonObject double_page = viewer.value(QStringLiteral("double_page")).toObject();
    QCOMPARE(double_page.value(QStringLiteral("enabled")), QJsonValue(false));
    QCOMPARE(double_page.value(QStringLiteral("first_page_single")), QJsonValue(true));
    QCOMPARE(double_page.value(QStringLiteral("wide_page_single")), QJsonValue(true));
    const QJsonObject preview = viewer.value(QStringLiteral("preview_mode")).toObject();
    QCOMPARE(preview.value(QStringLiteral("animation_double_page")).toString(),
             QStringLiteral("play_both"));
    const QJsonObject performance = root.value(QStringLiteral("performance")).toObject();
    QCOMPARE(performance.value(QStringLiteral("max_image_megapixels")).toInt(), 100);
    QCOMPARE(performance.value(QStringLiteral("thread_count")).toInt(-1), 0);
    QCOMPARE(performance.value(QStringLiteral("read_thread_count")).toInt(), 2);
    QCOMPARE(performance.value(QStringLiteral("decode_memory_limit_mb")).toInt(), 128);
    const QJsonObject cache = root.value(QStringLiteral("cache")).toObject();
    QCOMPARE(cache.value(QStringLiteral("thumbnail_memory_limit_mb")).toInt(), 128);
    QCOMPARE(cache.value(QStringLiteral("memory_limit_mb")).toInt(), 256);
    QCOMPARE(cache.value(QStringLiteral("archive_memory_limit_mb")).toInt(), 256);
    QCOMPARE(cache.value(QStringLiteral("preload_pages")).toInt(), 3);
    const QJsonObject files = root.value(QStringLiteral("file_operations")).toObject();
    QCOMPARE(files.value(QStringLiteral("confirm_move_to_trash")), QJsonValue(true));
    QCOMPARE(files.value(QStringLiteral("use_trash")), QJsonValue(true));
    QCOMPARE(files.value(QStringLiteral("external_program")), QJsonValue(QString()));
    QCOMPARE(files.value(QStringLiteral("external_programs")), QJsonValue(QJsonArray()));  // M30
    QVERIFY(root.value(QStringLiteral("keyboard_shortcuts")).isObject());
    const QJsonObject archive = root.value(QStringLiteral("archive")).toObject();
    QCOMPARE(archive.value(QStringLiteral("detect_filename_encoding")), QJsonValue(true));
    QCOMPARE(archive.value(QStringLiteral("fallback_filename_encoding")).toString(),
             FilenameDecoder::NameOf(FallbackEncodingForSystem(QLocale::system().uiLanguages())));
}

void TestSettings::load_archiveInvalidValues_useDefaults()
{
    WriteSettingsFile(R"({
        "archive": { "detect_filename_encoding": "yes", "fallback_filename_encoding": "utf-16" }
    })");
    Settings settings(SettingsPath());
    const Settings::LoadResult result = settings.Load();
    QVERIFY(settings.GetDetectFilenameEncoding());
    QCOMPARE(settings.GetFallbackFilenameEncoding(),
             FallbackEncodingForSystem(QLocale::system().uiLanguages()));
    QCOMPARE(result.warnings.size(), 2);
}

void TestSettings::setFallbackFilenameEncoding_eachValue_isSavedByItsName_data()
{
    QTest::addColumn<FilenameDecoder::Encoding>("encoding");
    QTest::addColumn<QString>("name");
    QTest::newRow("shift-jis") << FilenameDecoder::Encoding::ShiftJis << QStringLiteral("cp932");
    QTest::newRow("big5") << FilenameDecoder::Encoding::Big5 << QStringLiteral("cp950");
    QTest::newRow("gbk") << FilenameDecoder::Encoding::Gbk << QStringLiteral("cp936");
    QTest::newRow("euc-kr") << FilenameDecoder::Encoding::EucKr << QStringLiteral("cp949");
}

void TestSettings::setFallbackFilenameEncoding_eachValue_isSavedByItsName()
{
    QFETCH(FilenameDecoder::Encoding, encoding);
    QFETCH(QString, name);
    Settings settings(SettingsPath());
    settings.Load();
    settings.SetFallbackFilenameEncoding(encoding);
    settings.SetDetectFilenameEncoding(false);
    QVERIFY(settings.Save());
    const QJsonObject archive = ReadSettingsFile().value(QStringLiteral("archive")).toObject();
    QCOMPARE(archive.value(QStringLiteral("fallback_filename_encoding")).toString(), name);
    QCOMPARE(archive.value(QStringLiteral("detect_filename_encoding")), QJsonValue(false));

    Settings again(SettingsPath());
    again.Load();
    QCOMPARE(again.GetFallbackFilenameEncoding(), encoding);
    QVERIFY(!again.GetDetectFilenameEncoding());
}

void TestSettings::load_invalidValues_useDefaults()
{
    WriteSettingsFile(R"({
        "ui": { "language": "klingon", "window_geometry": "not base64 !" },
        "diagnostics": { "log_level": 3, "max_log_files": "ten" }
    })");
    Settings settings(SettingsPath());
    const Settings::LoadResult result = settings.Load();

    QVERIFY(result.backup_file.isEmpty());
    QCOMPARE(settings.GetLanguage(), QStringLiteral("system"));
    QVERIFY(settings.GetWindowGeometry().isEmpty());
    QCOMPARE(settings.GetLogLevel(), LogLevel::Info);
    QCOMPARE(settings.GetMaxLogFiles(), 10);

    const QString warnings = result.warnings.join(QLatin1Char('\n'));
    QCOMPARE(result.warnings.size(), 4);
    for (const char* key : {"ui.language", "ui.window_geometry", "diagnostics.log_level",
                            "diagnostics.max_log_files"}) {
        QVERIFY2(warnings.contains(QLatin1String(key)), qPrintable(warnings));
    }
}

void TestSettings::load_maxLogFilesOutOfRange_usesDefault_data()
{
    QTest::addColumn<QByteArray>("value");
    QTest::newRow("zero") << QByteArray("0");
    QTest::newRow("negative") << QByteArray("-5");
    QTest::newRow("too many") << QByteArray("1000");
    QTest::newRow("fraction") << QByteArray("2.5");
}

void TestSettings::load_maxLogFilesOutOfRange_usesDefault()
{
    QFETCH(QByteArray, value);
    WriteSettingsFile(R"({ "diagnostics": { "max_log_files": )" + value + "} }");
    Settings settings(SettingsPath());
    const Settings::LoadResult result = settings.Load();
    QCOMPARE(settings.GetMaxLogFiles(), 10);
    QCOMPARE(result.warnings.size(), 1);
}

void TestSettings::load_readingHistoryLimit_checksRange_data()
{
    // docs/milestones/M30-startup-history.md, 設計重點 3.1: 10 to 1000, the
    // values between the steps too.
    QTest::addColumn<QByteArray>("value");
    QTest::addColumn<int>("expected");
    QTest::addColumn<bool>("warned");
    QTest::newRow("smallest") << QByteArray("10") << 10 << false;
    QTest::newRow("largest") << QByteArray("1000") << 1000 << false;
    QTest::newRow("between the steps") << QByteArray("37") << 37 << false;
    QTest::newRow("too few") << QByteArray("9") << 200 << true;
    QTest::newRow("too many") << QByteArray("1001") << 200 << true;
    QTest::newRow("fraction") << QByteArray("20.5") << 200 << true;
    QTest::newRow("not a number") << QByteArray(R"("many")") << 200 << true;
}

void TestSettings::load_readingHistoryLimit_checksRange()
{
    QFETCH(QByteArray, value);
    QFETCH(int, expected);
    QFETCH(bool, warned);
    WriteSettingsFile(R"({ "viewer": { "reading_history": { "max_entries": )" + value + "} } }");
    Settings settings(SettingsPath());
    const Settings::LoadResult result = settings.Load();
    QCOMPARE(settings.GetReadingHistoryLimit(), expected);
    QCOMPARE(result.warnings.size(), warned ? 1 : 0);
    if (warned) {
        QVERIFY2(
            result.warnings.first().contains(QLatin1String("viewer.reading_history.max_entries")),
            qPrintable(result.warnings.first()));
    }
}

void TestSettings::setReadingHistoryLimit_outOfRange_isClamped()
{
    Settings settings(SettingsPath());
    settings.Load();
    settings.SetReadingHistoryLimit(5);
    QCOMPARE(settings.GetReadingHistoryLimit(), 10);
    settings.SetReadingHistoryLimit(5000);
    QCOMPARE(settings.GetReadingHistoryLimit(), 1000);
}

void TestSettings::setStartupOpen_eachValue_isSavedByItsName_data()
{
    // docs/milestones/M30-startup-history.md, 設計重點 1.1.
    QTest::addColumn<int>("value");
    QTest::addColumn<QString>("name");
    QTest::newRow("welcome") << int(StartupOpen::Welcome) << QStringLiteral("welcome");
    QTest::newRow("last folder") << int(StartupOpen::LastFolder) << QStringLiteral("last_folder");
    QTest::newRow("last location")
        << int(StartupOpen::LastLocation) << QStringLiteral("last_location");
}

void TestSettings::setStartupOpen_eachValue_isSavedByItsName()
{
    QFETCH(int, value);
    QFETCH(QString, name);
    const auto open = static_cast<StartupOpen>(value);
    {
        Settings settings(SettingsPath());
        settings.Load();
        settings.SetStartupOpen(open);
        QVERIFY(settings.Save());
    }
    QCOMPARE(ReadSettingsFile()
                 .value(QStringLiteral("viewer"))
                 .toObject()
                 .value(QStringLiteral("startup"))
                 .toString(),
             name);
    Settings settings(SettingsPath());
    QVERIFY(settings.Load().warnings.isEmpty());
    QCOMPARE(settings.GetStartupOpen(), open);
}

void TestSettings::setLastView_values_areSavedAndReadBack()
{
    // 設計重點 1.2: beside the last location.
    const LastView preview{ViewMode::Preview, QStringLiteral("045.jpg"), 44, QString()};
    const LastView thumbnails{ViewMode::Thumbnail, QString(), 0, QStringLiteral("第2卷.zip")};
    for (const LastView& view : {preview, thumbnails}) {
        {
            Settings settings(SettingsPath());
            settings.Load();
            settings.SetLastView(view);
            QVERIFY(settings.Save());
        }
        Settings settings(SettingsPath());
        QVERIFY(settings.Load().warnings.isEmpty());
        QCOMPARE(settings.GetLastView(), view);
    }
    const QJsonObject last = ReadSettingsFile()
                                 .value(QStringLiteral("viewer"))
                                 .toObject()
                                 .value(QStringLiteral("last_location"))
                                 .toObject();
    QCOMPARE(last.value(QStringLiteral("selected")).toString(), QStringLiteral("第2卷.zip"));
    // The reading mode's by its name.
    Settings settings(SettingsPath());
    settings.Load();
    settings.SetLastView(LastView{ViewMode::Reading, QStringLiteral("1.jpg"), 0, QString()});
    QVERIFY(settings.Save());
    QCOMPARE(ReadSettingsFile()
                 .value(QStringLiteral("viewer"))
                 .toObject()
                 .value(QStringLiteral("last_location"))
                 .toObject()
                 .value(QStringLiteral("mode"))
                 .toString(),
             QStringLiteral("reading"));
}

void TestSettings::load_startupAndLastViewInvalid_useDefaults()
{
    WriteSettingsFile(R"({ "viewer": { "startup": "sometimes",
        "last_location": { "mode": "tv", "page_name": 3, "page_index": -1,
                           "selected": [] } } })");
    Settings settings(SettingsPath());
    const Settings::LoadResult result = settings.Load();
    QCOMPARE(settings.GetStartupOpen(), StartupOpen::LastFolder);
    QCOMPARE(settings.GetLastView(), LastView{});
    const QString warnings = result.warnings.join(QLatin1Char('\n'));
    QCOMPARE(result.warnings.size(), 5);
    for (const char* key :
         {"viewer.startup", "viewer.last_location.mode", "viewer.last_location.page_name",
          "viewer.last_location.page_index", "viewer.last_location.selected"}) {
        QVERIFY2(warnings.contains(QLatin1String(key)), qPrintable(warnings));
    }
}

void TestSettings::setExternalPrograms_list_isSavedWithTheFirstForBefore()
{
    // docs/milestones/M30-startup-history.md, 設計重點 4: in order, the
    // first the one Open with External Program starts; 1.5.0's one program
    // written with it, which 1.5.0 then starts.
    const QList<ExternalProgram> programs{
        {QStringLiteral("Photoshop"), QStringLiteral("C:/Programs/Adobe/Photoshop.exe")},
        {QStringLiteral("XnView"), QStringLiteral("C:/Programs/XnView/xnview.exe")},
    };
    {
        Settings settings(SettingsPath());
        settings.Load();
        settings.SetExternalPrograms(programs);
        QVERIFY(settings.Save());
    }
    const QJsonObject files =
        ReadSettingsFile().value(QStringLiteral("file_operations")).toObject();
    QCOMPARE(files.value(QStringLiteral("external_program")).toString(),
             QStringLiteral("C:/Programs/Adobe/Photoshop.exe"));
    const QJsonArray list = files.value(QStringLiteral("external_programs")).toArray();
    QCOMPARE(list.size(), 2);
    QCOMPARE(list.at(1).toObject().value(QStringLiteral("name")).toString(),
             QStringLiteral("XnView"));
    QCOMPARE(list.at(1).toObject().value(QStringLiteral("path")).toString(),
             QStringLiteral("C:/Programs/XnView/xnview.exe"));
    Settings settings(SettingsPath());
    QVERIFY(settings.Load().warnings.isEmpty());
    QCOMPARE(settings.GetExternalPrograms(), programs);
    // None: the system's, and 1.5.0's empty too.
    settings.SetExternalPrograms({});
    QVERIFY(settings.Save());
    QCOMPARE(ReadSettingsFile()
                 .value(QStringLiteral("file_operations"))
                 .toObject()
                 .value(QStringLiteral("external_program")),
             QJsonValue(QString()));
}

void TestSettings::load_oneExternalProgramOfBefore_becomesTheFirst()
{
    // 設計重點 4.3: 1.5.0's settings, named by its file.
    WriteSettingsFile(
        R"({ "file_operations": { "external_program": "C:/Programs/XnView/xnview.exe" } })");
    Settings settings(SettingsPath());
    QVERIFY(settings.Load().warnings.isEmpty());
    QCOMPARE(settings.GetExternalPrograms(),
             (QList<ExternalProgram>{
                 {QStringLiteral("xnview"), QStringLiteral("C:/Programs/XnView/xnview.exe")}}));
    // Spaces alone: none.
    WriteSettingsFile(R"({ "file_operations": { "external_program": "  " } })");
    Settings blank(SettingsPath());
    blank.Load();
    QVERIFY(blank.GetExternalPrograms().isEmpty());
}

void TestSettings::load_oneExternalProgramAndAList_theListIsKept()
{
    // Written by 1.6.0, the list set: the one program is its first, or
    // nothing (1.5.0 changed it since: the list stays).
    WriteSettingsFile(R"({ "file_operations": { "external_program": "C:/old.exe",
        "external_programs": [ { "name": "Viewer", "path": "C:/viewer.exe" } ] } })");
    Settings settings(SettingsPath());
    QVERIFY(settings.Load().warnings.isEmpty());
    QCOMPARE(settings.GetExternalPrograms(),
             (QList<ExternalProgram>{{QStringLiteral("Viewer"), QStringLiteral("C:/viewer.exe")}}));
}

void TestSettings::load_externalProgramsInvalid_useNone_data()
{
    QTest::addColumn<QByteArray>("value");
    QTest::newRow("not a list") << QByteArray(R"("C:/viewer.exe")");
    QTest::newRow("not an object") << QByteArray(R"([ "C:/viewer.exe" ])");
    QTest::newRow("no path") << QByteArray(R"([ { "name": "Viewer" } ])");
    QTest::newRow("empty path") << QByteArray(R"([ { "name": "Viewer", "path": " " } ])");
    QTest::newRow("name not text") << QByteArray(R"([ { "name": 5, "path": "C:/viewer.exe" } ])");
}

void TestSettings::load_externalProgramsInvalid_useNone()
{
    QFETCH(QByteArray, value);
    WriteSettingsFile(R"({ "file_operations": { "external_programs": )" + value + "} }");
    Settings settings(SettingsPath());
    const Settings::LoadResult result = settings.Load();
    QVERIFY(settings.GetExternalPrograms().isEmpty());
    QCOMPARE(result.warnings.size(), 1);
    QVERIFY2(result.warnings.first().contains(QLatin1String("file_operations.external_programs")),
             qPrintable(result.warnings.first()));
}

void TestSettings::load_logLevel_readsEveryLevel_data()
{
    QTest::addColumn<QByteArray>("value");
    QTest::addColumn<LogLevel>("level");
    QTest::newRow("debug") << QByteArray("debug") << LogLevel::Debug;
    QTest::newRow("info") << QByteArray("info") << LogLevel::Info;
    QTest::newRow("warning") << QByteArray("warning") << LogLevel::Warning;
}

void TestSettings::load_logLevel_readsEveryLevel()
{
    QFETCH(QByteArray, value);
    QFETCH(LogLevel, level);
    WriteSettingsFile(R"({ "diagnostics": { "log_level": ")" + value + "\" } }");
    Settings settings(SettingsPath());
    QVERIFY(settings.Load().warnings.isEmpty());
    QCOMPARE(settings.GetLogLevel(), level);
}

void TestSettings::load_corruptFile_backsUpAndUsesDefaults()
{
    WriteSettingsFile("{");
    Settings settings(SettingsPath());
    const Settings::LoadResult result = settings.Load();

    QVERIFY(result.file_existed);
    QVERIFY(!result.backup_file.isEmpty());
    QVERIFY2(
        QFileInfo(result.backup_file).fileName().startsWith(QStringLiteral("settings.json.bad-")),
        qPrintable(result.backup_file));
    QVERIFY(!result.warnings.isEmpty());
    QVERIFY(!QFile::exists(SettingsPath()));

    QFile backup(result.backup_file);
    QVERIFY(backup.open(QIODevice::ReadOnly));
    QCOMPARE(backup.readAll(), QByteArray("{"));
    QCOMPARE(settings.GetLanguage(), QStringLiteral("system"));

    // The defaults can be saved again.
    QVERIFY(settings.Save());
    QVERIFY(QFile::exists(SettingsPath()));
}

void TestSettings::load_corruptFileKept_staysAndIsNotReplaced()
{
    // For a start that only says that the running program does not respond
    // (M24): the file is that program's.
    WriteSettingsFile("{");
    Settings settings(SettingsPath());
    const Settings::LoadResult result = settings.Load(Settings::Invalid::Keep);

    QVERIFY(result.file_existed);
    QVERIFY(result.backup_file.isEmpty());
    QVERIFY(!result.warnings.isEmpty());
    QCOMPARE(settings.GetLanguage(), QStringLiteral("system"));
    QVERIFY(!settings.Save());
    QFile file(SettingsPath());
    QVERIFY(file.open(QIODevice::ReadOnly));
    QCOMPARE(file.readAll(), QByteArray("{"));
}

void TestSettings::load_topLevelNotObject_isTreatedAsCorrupt()
{
    WriteSettingsFile("[1, 2, 3]");
    Settings settings(SettingsPath());
    const Settings::LoadResult result = settings.Load();
    QVERIFY(!result.backup_file.isEmpty());
    QVERIFY(QFile::exists(result.backup_file));
}

void TestSettings::load_unreadableFile_refusesToSave()
{
    // A folder in place of the file cannot be read or moved aside as a file:
    // saving must not replace something the user may still want.
    QVERIFY(QDir().mkpath(SettingsPath()));
    Settings settings(SettingsPath());
    const Settings::LoadResult result = settings.Load();
    QVERIFY(!result.warnings.isEmpty());
    QCOMPARE(settings.GetLanguage(), QStringLiteral("system"));

    QString error;
    QVERIFY(!settings.Save(&error));
    QVERIFY(!error.isEmpty());
    QVERIFY(QFileInfo(SettingsPath()).isDir());
}

void TestSettings::save_withoutLoad_isRefused()
{
    // Saving before loading would replace the user's settings with defaults.
    const QByteArray content(R"({ "ui": { "language": "en" } })");
    WriteSettingsFile(content);
    Settings settings(SettingsPath());
    settings.SetWindowGeometry(QByteArray("abc"));
    QString error;
    QVERIFY(!settings.Save(&error));
    QVERIFY(!error.isEmpty());

    QFile file(SettingsPath());
    QVERIFY(file.open(QIODevice::ReadOnly));
    QCOMPARE(file.readAll(), content);
}

void TestSettings::save_keepsUnknownKeys()
{
    WriteSettingsFile(R"({
        "ui": { "language": "en", "future_option": 1 },
        "other_section": { "flag": true }
    })");
    Settings settings(SettingsPath());
    QVERIFY(settings.Load().warnings.isEmpty());
    settings.SetWindowGeometry(QByteArray("abc"));
    QVERIFY(settings.Save());

    const QJsonObject root = ReadSettingsFile();
    const QJsonObject ui = root.value(QStringLiteral("ui")).toObject();
    QCOMPARE(ui.value(QStringLiteral("language")).toString(), QStringLiteral("en"));
    QCOMPARE(ui.value(QStringLiteral("future_option")).toInt(), 1);
    QVERIFY(root.value(QStringLiteral("other_section"))
                .toObject()
                .value(QStringLiteral("flag"))
                .toBool());
}

void TestSettings::save_createsMissingFolder()
{
    const QString path = dir_->filePath(QStringLiteral("a/b/settings.json"));
    Settings settings(path);
    settings.Load();
    QString error;
    QVERIFY2(settings.Save(&error), qPrintable(error));
    QVERIFY(QFile::exists(path));
}

void TestSettings::save_unwritableLocation_fails()
{
    // A file where the folder should be.
    WriteSettingsFile("{}");
    const QString path = SettingsPath() + QStringLiteral("/settings.json");
    Settings settings(path);
    settings.Load();
    QString error;
    QVERIFY(!settings.Save(&error));
    QVERIFY(!error.isEmpty());
}

void TestSettings::load_viewerAndUiInvalidValues_useDefaults()
{
    WriteSettingsFile(R"({
        "ui": { "font_size": "big", "theme": "blue",
                "layout": { "top_bar": "hide", "bottom_bar": true } },
        "viewer": {
            "sort": { "key": "colour", "descending": "yes", "natural": "no" },
            "show_hidden_items": "yes",
            "search": { "subfolders": 1, "kind": "pictures", "levels": 21,
                        "exclude_folders_without_images": "no", "show_conditions": 1,
                        "group_by_folder": "yes", "group_descending": 0 },
            "last_location": { "host": 5, "inner": [] },
            "thumbnail_mode": { "thumbnail_size": 1000 },
            "preview_mode": {
                "slider_thumbnails": "on",
                "auto_hide_top_bar": "yes",
                "auto_hide_bottom_bar": 1,
                "display_mode": "huge",
                "at_last_page": "loop"
            },
            "reading_direction": "top_to_bottom"
        },
        "mouse": { "preview_wheel": "scroll", "preview_click_to_turn": "no" },
        "keyboard_shortcuts": "Ctrl+Q"
    })");
    Settings settings(SettingsPath());
    const Settings::LoadResult result = settings.Load();

    QCOMPARE(settings.GetFontSize(), 0);
    QCOMPARE(settings.GetTheme(), ThemePreference::Dark);
    QCOMPARE(settings.GetSortOptions(), SortOptions{});
    QVERIFY(!settings.GetShowHiddenItems());
    QCOMPARE(settings.GetSearchOptions(), SearchOptions{});
    QVERIFY(!settings.GetShowSearchConditions());
    QCOMPARE(settings.GetSearchLevels(), 5);
    QCOMPARE(settings.GetSearchGrouping(), SearchGrouping{});
    QVERIFY(settings.GetLastLocation().host.isEmpty());
    QCOMPARE(settings.GetThumbnailSize(), 200);
    QVERIFY(settings.GetSliderThumbnails());
    // The layout's set (invalid), 1.3.0's not taken over (not true either).
    QCOMPARE(settings.GetBarMode(LayoutBar::Top), BarMode::Shown);
    QCOMPARE(settings.GetBarMode(LayoutBar::Bottom), BarMode::Shown);
    QCOMPARE(settings.GetPreviewDisplayMode(), DisplayMode::FitWindow);
    QCOMPARE(settings.GetAtLastPage(), AtLastPage::NextFolder);
    QCOMPARE(settings.GetReadingDirection(), ReadingDirection::RightToLeft);
    QVERIFY(!settings.GetPreviewWheelZooms());
    QVERIFY(settings.GetPreviewClickToTurn());
    QVERIFY(settings.GetKeyboardShortcuts().isEmpty());

    const QString warnings = result.warnings.join(QLatin1Char('\n'));
    QCOMPARE(result.warnings.size(), 25);
    for (const char* key : {"ui.font_size",
                            "ui.theme",
                            "ui.layout.top_bar",
                            "ui.layout.bottom_bar",
                            "viewer.sort.key",
                            "viewer.sort.descending",
                            "viewer.sort.natural",
                            "viewer.show_hidden_items",
                            "viewer.search.subfolders",
                            "viewer.search.kind",
                            "viewer.search.exclude_folders_without_images",
                            "viewer.search.show_conditions",
                            "viewer.search.levels",
                            "viewer.search.group_by_folder",
                            "viewer.search.group_descending",
                            "viewer.last_location.host",
                            "viewer.last_location.inner",
                            "viewer.thumbnail_mode.thumbnail_size",
                            "viewer.preview_mode.slider_thumbnails",
                            "viewer.preview_mode.display_mode",
                            "viewer.preview_mode.at_last_page",
                            "viewer.reading_direction",
                            "mouse.preview_wheel",
                            "mouse.preview_click_to_turn",
                            "keyboard_shortcuts"}) {
        QVERIFY2(warnings.contains(QLatin1String(key)), qPrintable(warnings));
    }
}

void TestSettings::load_fontSize_checksRange_data()
{
    QTest::addColumn<QByteArray>("value");
    QTest::addColumn<int>("expected");
    QTest::newRow("system") << QByteArray("0") << 0;
    QTest::newRow("smallest") << QByteArray("8") << 8;
    QTest::newRow("middle") << QByteArray("12") << 12;
    QTest::newRow("largest") << QByteArray("32") << 32;
    QTest::newRow("too small") << QByteArray("7") << 0;
    QTest::newRow("too large") << QByteArray("33") << 0;
    QTest::newRow("fraction") << QByteArray("12.5") << 0;
    QTest::newRow("negative") << QByteArray("-9") << 0;
}

void TestSettings::load_fontSize_checksRange()
{
    QFETCH(QByteArray, value);
    QFETCH(int, expected);
    WriteSettingsFile(R"({ "ui": { "font_size": )" + value + "} }");
    Settings settings(SettingsPath());
    settings.Load();
    QCOMPARE(settings.GetFontSize(), expected);
}

void TestSettings::load_filenameFontSize_checksRange_data()
{
    QTest::addColumn<QByteArray>("value");
    QTest::addColumn<int>("expected");
    QTest::newRow("the interface's") << QByteArray("0") << 0;
    QTest::newRow("smallest") << QByteArray("8") << 8;
    QTest::newRow("largest") << QByteArray("32") << 32;
    QTest::newRow("too small") << QByteArray("7") << 0;
    QTest::newRow("too large") << QByteArray("33") << 0;
    QTest::newRow("fraction") << QByteArray("12.5") << 0;
    QTest::newRow("text") << QByteArray("\"big\"") << 0;
}

void TestSettings::load_filenameFontSize_checksRange()
{
    QFETCH(QByteArray, value);
    QFETCH(int, expected);
    WriteSettingsFile(R"({ "viewer": { "thumbnail_mode": { "filename_font_size": )" + value +
                      "} } }");
    Settings settings(SettingsPath());
    settings.Load();
    QCOMPARE(settings.GetFilenameFontSize(), expected);
}

void TestSettings::load_thumbnailSize_checksRange_data()
{
    QTest::addColumn<QByteArray>("value");
    QTest::addColumn<int>("expected");
    QTest::newRow("smallest") << QByteArray("64") << 64;
    QTest::newRow("a step") << QByteArray("128") << 128;
    QTest::newRow("between steps") << QByteArray("150") << 150;
    QTest::newRow("largest") << QByteArray("512") << 512;
    QTest::newRow("too small") << QByteArray("63") << 200;
    QTest::newRow("too large") << QByteArray("513") << 200;
    QTest::newRow("fraction") << QByteArray("100.5") << 200;
}

void TestSettings::load_thumbnailSize_checksRange()
{
    QFETCH(QByteArray, value);
    QFETCH(int, expected);
    WriteSettingsFile(R"({ "viewer": { "thumbnail_mode": { "thumbnail_size": )" + value + "} } }");
    Settings settings(SettingsPath());
    settings.Load();
    QCOMPARE(settings.GetThumbnailSize(), expected);
}

void TestSettings::load_maxImageMegapixels_checksRange_data()
{
    QTest::addColumn<QByteArray>("value");
    QTest::addColumn<int>("expected");
    QTest::newRow("smallest") << QByteArray("10") << 10;
    QTest::newRow("middle") << QByteArray("250") << 250;
    QTest::newRow("largest") << QByteArray("1000") << 1000;
    QTest::newRow("too small") << QByteArray("9") << 100;
    QTest::newRow("too large") << QByteArray("1001") << 100;
    QTest::newRow("fraction") << QByteArray("50.5") << 100;
    QTest::newRow("text") << QByteArray("\"100\"") << 100;
}

void TestSettings::load_maxImageMegapixels_checksRange()
{
    QFETCH(QByteArray, value);
    QFETCH(int, expected);
    WriteSettingsFile(R"({ "performance": { "max_image_megapixels": )" + value + "} }");
    Settings settings(SettingsPath());
    settings.Load();
    QCOMPARE(settings.GetMaxImageMegapixels(), expected);
}

void TestSettings::load_threadCount_checksRange_data()
{
    QTest::addColumn<QByteArray>("value");
    QTest::addColumn<int>("expected");
    QTest::newRow("one per processor") << QByteArray("0") << 0;
    QTest::newRow("one") << QByteArray("1") << 1;
    QTest::newRow("largest") << QByteArray("64") << 64;
    QTest::newRow("negative") << QByteArray("-1") << 0;
    QTest::newRow("too large") << QByteArray("65") << 0;
    QTest::newRow("fraction") << QByteArray("2.5") << 0;
    QTest::newRow("text") << QByteArray("\"4\"") << 0;
}

void TestSettings::load_threadCount_checksRange()
{
    QFETCH(QByteArray, value);
    QFETCH(int, expected);
    WriteSettingsFile(R"({ "performance": { "thread_count": )" + value + "} }");
    Settings settings(SettingsPath());
    settings.Load();
    QCOMPARE(settings.GetThreadCount(), expected);
}

void TestSettings::load_sortKey_readsEveryKey_data()
{
    QTest::addColumn<QByteArray>("key");
    QTest::addColumn<SortKey>("expected");
    QTest::newRow("name") << QByteArray("name") << SortKey::Name;
    QTest::newRow("modified") << QByteArray("modified") << SortKey::Modified;
    QTest::newRow("size") << QByteArray("size") << SortKey::Size;
}

void TestSettings::load_sortKey_readsEveryKey()
{
    QFETCH(QByteArray, key);
    QFETCH(SortKey, expected);
    WriteSettingsFile(R"({ "viewer": { "sort": { "key": ")" + key +
                      R"(", "descending": true } } })");
    Settings settings(SettingsPath());
    settings.Load();
    QCOMPARE(settings.GetSortOptions(), (SortOptions{expected, true}));
}

void TestSettings::load_keyboardShortcuts_returnsObject()
{
    WriteSettingsFile(R"({ "keyboard_shortcuts": { "global": { "go_up": "Alt+Up" } } })");
    Settings settings(SettingsPath());
    const Settings::LoadResult result = settings.Load();
    QVERIFY(result.warnings.isEmpty());
    const QJsonObject global =
        settings.GetKeyboardShortcuts().value(QStringLiteral("global")).toObject();
    QCOMPARE(global.value(QStringLiteral("go_up")).toString(), QStringLiteral("Alt+Up"));
}

void TestSettings::load_theme_readsEveryTheme_data()
{
    QTest::addColumn<QByteArray>("value");
    QTest::addColumn<ThemePreference>("expected");
    QTest::addColumn<bool>("valid");
    QTest::newRow("dark") << QByteArray("dark") << ThemePreference::Dark << true;
    QTest::newRow("light") << QByteArray("light") << ThemePreference::Light << true;
    QTest::newRow("system") << QByteArray("system") << ThemePreference::System << true;
    // The values are lowercase, like the other settings.
    QTest::newRow("wrong case") << QByteArray("Light") << ThemePreference::Dark << false;
}

void TestSettings::load_theme_readsEveryTheme()
{
    QFETCH(QByteArray, value);
    QFETCH(ThemePreference, expected);
    QFETCH(bool, valid);
    WriteSettingsFile(R"({ "ui": { "theme": ")" + value + R"(" } })");
    Settings settings(SettingsPath());
    const Settings::LoadResult result = settings.Load();
    QCOMPARE(settings.GetTheme(), expected);
    QCOMPARE(result.warnings.isEmpty(), valid);
}

void TestSettings::load_readThreadCount_checksRange_data()
{
    QTest::addColumn<QByteArray>("value");
    QTest::addColumn<int>("expected");
    QTest::newRow("one") << QByteArray("1") << 1;
    QTest::newRow("largest") << QByteArray("8") << 8;
    QTest::newRow("zero") << QByteArray("0") << 2;
    QTest::newRow("too large") << QByteArray("9") << 2;
    QTest::newRow("fraction") << QByteArray("1.5") << 2;
    QTest::newRow("text") << QByteArray("\"4\"") << 2;
}

void TestSettings::load_readThreadCount_checksRange()
{
    QFETCH(QByteArray, value);
    QFETCH(int, expected);
    WriteSettingsFile(R"({ "performance": { "read_thread_count": )" + value + "} }");
    Settings settings(SettingsPath());
    settings.Load();
    QCOMPARE(settings.GetReadThreadCount(), expected);
}

void TestSettings::load_thumbnailMemoryLimit_checksRange_data()
{
    QTest::addColumn<QByteArray>("value");
    QTest::addColumn<int>("expected");
    QTest::newRow("smallest") << QByteArray("64") << 64;
    QTest::newRow("between steps") << QByteArray("300") << 300;
    QTest::newRow("largest") << QByteArray("4096") << 4096;
    QTest::newRow("too small") << QByteArray("63") << 128;
    QTest::newRow("too large") << QByteArray("4097") << 128;
    QTest::newRow("fraction") << QByteArray("100.5") << 128;
}

void TestSettings::load_thumbnailMemoryLimit_checksRange()
{
    QFETCH(QByteArray, value);
    QFETCH(int, expected);
    WriteSettingsFile(R"({ "cache": { "thumbnail_memory_limit_mb": )" + value + "} }");
    Settings settings(SettingsPath());
    settings.Load();
    QCOMPARE(settings.GetThumbnailMemoryLimitMb(), expected);
}

void TestSettings::load_pageMemoryLimit_checksRange_data()
{
    QTest::addColumn<QByteArray>("value");
    QTest::addColumn<int>("expected");
    QTest::newRow("smallest") << QByteArray("64") << 64;
    QTest::newRow("between steps") << QByteArray("300") << 300;
    QTest::newRow("largest") << QByteArray("4096") << 4096;
    QTest::newRow("too small") << QByteArray("63") << 256;
    QTest::newRow("too large") << QByteArray("4097") << 256;
    QTest::newRow("fraction") << QByteArray("100.5") << 256;
}

void TestSettings::load_pageMemoryLimit_checksRange()
{
    // cache.memory_limit_mb (M8): the pages of the preview mode kept.
    QFETCH(QByteArray, value);
    QFETCH(int, expected);
    WriteSettingsFile(R"({ "cache": { "memory_limit_mb": )" + value + "} }");
    Settings settings(SettingsPath());
    settings.Load();
    QCOMPARE(settings.GetPageMemoryLimitMb(), expected);
}

void TestSettings::load_decodeMemoryLimit_checksRange_data()
{
    QTest::addColumn<QByteArray>("value");
    QTest::addColumn<int>("expected");
    QTest::newRow("smallest") << QByteArray("64") << 64;
    QTest::newRow("between steps") << QByteArray("300") << 300;
    QTest::newRow("largest") << QByteArray("1024") << 1024;
    QTest::newRow("too small") << QByteArray("63") << 128;
    QTest::newRow("too large") << QByteArray("1025") << 128;
    QTest::newRow("fraction") << QByteArray("100.5") << 128;
}

void TestSettings::load_decodeMemoryLimit_checksRange()
{
    // performance.decode_memory_limit_mb (M18.5): the decoding memory budget.
    QFETCH(QByteArray, value);
    QFETCH(int, expected);
    WriteSettingsFile(R"({ "performance": { "decode_memory_limit_mb": )" + value + "} }");
    Settings settings(SettingsPath());
    settings.Load();
    QCOMPARE(settings.GetDecodeMemoryLimitMb(), expected);
}

void TestSettings::load_archiveMemoryLimit_checksRange_data()
{
    QTest::addColumn<QByteArray>("value");
    QTest::addColumn<int>("expected");
    QTest::newRow("smallest") << QByteArray("64") << 64;
    QTest::newRow("between steps") << QByteArray("300") << 300;
    QTest::newRow("largest") << QByteArray("4096") << 4096;
    QTest::newRow("too small") << QByteArray("63") << 256;
    QTest::newRow("too large") << QByteArray("4097") << 256;
    QTest::newRow("fraction") << QByteArray("100.5") << 256;
}

void TestSettings::load_archiveMemoryLimit_checksRange()
{
    // cache.archive_memory_limit_mb (M18.5): what solid archives keep of what
    // they decompressed on the way, as the page cache's.
    QFETCH(QByteArray, value);
    QFETCH(int, expected);
    WriteSettingsFile(R"({ "cache": { "archive_memory_limit_mb": )" + value + "} }");
    Settings settings(SettingsPath());
    settings.Load();
    QCOMPARE(settings.GetArchiveMemoryLimitMb(), expected);
}

void TestSettings::load_preloadPages_checksRange_data()
{
    QTest::addColumn<QByteArray>("value");
    QTest::addColumn<int>("expected");
    QTest::newRow("none") << QByteArray("0") << 0;
    QTest::newRow("most") << QByteArray("10") << 10;
    QTest::newRow("negative") << QByteArray("-1") << 3;
    QTest::newRow("too many") << QByteArray("11") << 3;
    QTest::newRow("fraction") << QByteArray("2.5") << 3;
    QTest::newRow("text") << QByteArray("\"3\"") << 3;
}

void TestSettings::load_preloadPages_checksRange()
{
    QFETCH(QByteArray, value);
    QFETCH(int, expected);
    WriteSettingsFile(R"({ "cache": { "preload_pages": )" + value + "} }");
    Settings settings(SettingsPath());
    settings.Load();
    QCOMPARE(settings.GetPreloadPages(), expected);
}

void TestSettings::load_fileOperationsAndNamesInvalidValues_useDefaults()
{
    WriteSettingsFile(R"({
        "file_operations": { "confirm_move_to_trash": "no", "use_trash": 0, "external_program": 5 },
        "viewer": { "thumbnail_mode": { "show_filenames": "false" } }
    })");
    Settings settings(SettingsPath());
    const Settings::LoadResult result = settings.Load();
    QCOMPARE(result.warnings.size(), 4);
    QVERIFY(settings.GetConfirmMoveToTrash());
    QVERIFY(settings.GetUseTrash());
    QVERIFY(settings.GetExternalPrograms().isEmpty());
    QVERIFY(settings.GetShowFilenames());
}

void TestSettings::writeCrashDump_default_isOnAndWhatIsSetIsKept()
{
    // docs/milestones/M10-progress-diagnostics.md, 當機傾印.
    {
        Settings settings(SettingsPath());
        settings.Load();
        QVERIFY(settings.GetWriteCrashDump());
        settings.SetWriteCrashDump(false);
        QVERIFY(settings.Save());
    }
    Settings settings(SettingsPath());
    settings.Load();
    QVERIFY(!settings.GetWriteCrashDump());
    // Not a bool: the default.
    WriteSettingsFile(R"({"diagnostics": {"write_crash_dump": "no"}})");
    Settings invalid(SettingsPath());
    QCOMPARE(invalid.Load().warnings.size(), 1);
    QVERIFY(invalid.GetWriteCrashDump());
}

void TestSettings::load_showDebugOverlayNotBool_usesDefault()
{
    WriteSettingsFile(R"({ "diagnostics": { "show_debug_overlay": "true" } })");
    Settings settings(SettingsPath());
    const Settings::LoadResult result = settings.Load();
    QCOMPARE(result.warnings.size(), 1);
    QVERIFY(!settings.GetShowDebugOverlay());
}

void TestSettings::setters_thenSaveAndLoad_keepTheValues()
{
    const QJsonObject shortcuts{
        {QStringLiteral("thumbnail_mode"),
         QJsonObject{{QStringLiteral("select_all"), QStringLiteral("Ctrl+Shift+A")}}},
    };
    const QString program = QStringLiteral("C:/Program Files/看圖/viewer.exe");
    {
        Settings settings(SettingsPath());
        settings.Load();
        settings.SetFontSize(16);
        settings.SetTheme(ThemePreference::Light);
        settings.SetThumbnailSize(320);
        settings.SetShowFilenames(false);
        settings.SetFilenameFontSize(14);
        settings.SetSliderThumbnails(false);
        settings.SetBarMode(LayoutBar::Top, BarMode::AutoHide);
        settings.SetBarMode(LayoutBar::Bottom, BarMode::AutoHide);
        settings.SetPreviewDisplayMode(DisplayMode::FitHeight);
        settings.SetAtLastPage(AtLastPage::Stay);
        settings.SetReadingDirection(ReadingDirection::LeftToRight);
        settings.SetPreviewWheelZooms(true);
        settings.SetPreviewClickToTurn(false);
        settings.SetConfirmMoveToTrash(false);
        settings.SetUseTrash(false);
        settings.SetExternalPrograms({{QStringLiteral("viewer"), program}});  // M30: a list
        settings.SetReadThreadCount(1);
        settings.SetThreadCount(6);
        settings.SetDecodeMemoryLimitMb(512);
        settings.SetThumbnailMemoryLimitMb(1024);
        settings.SetPageMemoryLimitMb(512);
        settings.SetArchiveMemoryLimitMb(1024);
        settings.SetPreloadPages(5);
        settings.SetMaxImageMegapixels(200);
        settings.SetLogLevel(LogLevel::Debug);
        settings.SetMaxLogFiles(20);
        settings.SetShowDebugOverlay(true);
        settings.SetKeyboardShortcuts(shortcuts);
        QString error;
        QVERIFY2(settings.Save(&error), qPrintable(error));
    }
    Settings settings(SettingsPath());
    const Settings::LoadResult result = settings.Load();
    QVERIFY2(result.warnings.isEmpty(), qPrintable(result.warnings.join(QLatin1Char('\n'))));
    QCOMPARE(settings.GetFontSize(), 16);
    QCOMPARE(settings.GetTheme(), ThemePreference::Light);
    QCOMPARE(settings.GetThumbnailSize(), 320);
    QVERIFY(!settings.GetShowFilenames());
    QCOMPARE(settings.GetFilenameFontSize(), 14);
    QVERIFY(!settings.GetSliderThumbnails());
    QCOMPARE(settings.GetBarMode(LayoutBar::Top), BarMode::AutoHide);
    QCOMPARE(settings.GetBarMode(LayoutBar::Bottom), BarMode::AutoHide);
    QCOMPARE(settings.GetPreviewDisplayMode(), DisplayMode::FitHeight);
    QCOMPARE(settings.GetAtLastPage(), AtLastPage::Stay);
    QCOMPARE(settings.GetReadingDirection(), ReadingDirection::LeftToRight);
    QVERIFY(settings.GetPreviewWheelZooms());
    QVERIFY(!settings.GetPreviewClickToTurn());
    QVERIFY(!settings.GetConfirmMoveToTrash());
    QVERIFY(!settings.GetUseTrash());
    QCOMPARE(settings.GetExternalPrograms(),
             (QList<ExternalProgram>{{QStringLiteral("viewer"), program}}));
    QCOMPARE(settings.GetReadThreadCount(), 1);
    QCOMPARE(settings.GetThreadCount(), 6);
    QCOMPARE(settings.GetDecodeMemoryLimitMb(), 512);
    QCOMPARE(settings.GetThumbnailMemoryLimitMb(), 1024);
    QCOMPARE(settings.GetPageMemoryLimitMb(), 512);
    QCOMPARE(settings.GetArchiveMemoryLimitMb(), 1024);
    QCOMPARE(settings.GetPreloadPages(), 5);
    QCOMPARE(settings.GetMaxImageMegapixels(), 200);
    QCOMPARE(settings.GetLogLevel(), LogLevel::Debug);
    QCOMPARE(settings.GetMaxLogFiles(), 20);
    QVERIFY(settings.GetShowDebugOverlay());
    QCOMPARE(settings.GetKeyboardShortcuts(), shortcuts);
}

void TestSettings::setters_valuesOutOfRange_areClamped()
{
    Settings settings(SettingsPath());
    settings.Load();
    settings.SetFontSize(5);
    QCOMPARE(settings.GetFontSize(), 8);
    settings.SetFontSize(40);
    QCOMPARE(settings.GetFontSize(), 32);
    settings.SetFontSize(-3);
    QCOMPARE(settings.GetFontSize(), 0);  // the system's size
    settings.SetFilenameFontSize(5);
    QCOMPARE(settings.GetFilenameFontSize(), 8);
    settings.SetFilenameFontSize(40);
    QCOMPARE(settings.GetFilenameFontSize(), 32);
    settings.SetFilenameFontSize(-1);
    QCOMPARE(settings.GetFilenameFontSize(), 0);  // the interface's size
    settings.SetThumbnailSize(10);
    QCOMPARE(settings.GetThumbnailSize(), 64);
    settings.SetThumbnailSize(1000);
    QCOMPARE(settings.GetThumbnailSize(), 512);
    settings.SetReadThreadCount(0);
    QCOMPARE(settings.GetReadThreadCount(), 1);
    settings.SetReadThreadCount(99);
    QCOMPARE(settings.GetReadThreadCount(), 8);
    settings.SetThreadCount(-1);
    QCOMPARE(settings.GetThreadCount(), 0);
    settings.SetThreadCount(100);
    QCOMPARE(settings.GetThreadCount(), 64);
    settings.SetThumbnailMemoryLimitMb(1);
    QCOMPARE(settings.GetThumbnailMemoryLimitMb(), 64);
    settings.SetThumbnailMemoryLimitMb(100000);
    QCOMPARE(settings.GetThumbnailMemoryLimitMb(), 4096);
    settings.SetPageMemoryLimitMb(1);
    QCOMPARE(settings.GetPageMemoryLimitMb(), 64);
    settings.SetPageMemoryLimitMb(100000);
    QCOMPARE(settings.GetPageMemoryLimitMb(), 4096);
    settings.SetArchiveMemoryLimitMb(1);
    QCOMPARE(settings.GetArchiveMemoryLimitMb(), 64);
    settings.SetArchiveMemoryLimitMb(100000);
    QCOMPARE(settings.GetArchiveMemoryLimitMb(), 4096);
    settings.SetPreloadPages(-1);
    QCOMPARE(settings.GetPreloadPages(), 0);
    settings.SetPreloadPages(99);
    QCOMPARE(settings.GetPreloadPages(), 10);
    settings.SetDecodeMemoryLimitMb(1);
    QCOMPARE(settings.GetDecodeMemoryLimitMb(), 64);
    settings.SetDecodeMemoryLimitMb(100000);
    QCOMPARE(settings.GetDecodeMemoryLimitMb(), 1024);
    settings.SetMaxImageMegapixels(1);
    QCOMPARE(settings.GetMaxImageMegapixels(), 10);
    settings.SetMaxImageMegapixels(5000);
    QCOMPARE(settings.GetMaxImageMegapixels(), 1000);
    settings.SetMaxLogFiles(0);
    QCOMPARE(settings.GetMaxLogFiles(), 1);
    settings.SetMaxLogFiles(500);
    QCOMPARE(settings.GetMaxLogFiles(), 100);
}

void TestSettings::getText_eachKind_asTheFileHasIt()
{
    // For the log of a change (M15, 待處理清單 M11-R1): in the file's words,
    // not the interface's.
    Settings settings(SettingsPath());
    settings.Load();
    settings.SetTheme(ThemePreference::Light);
    QCOMPARE(settings.GetText(QStringLiteral("ui.theme")), QStringLiteral("light"));
    settings.SetPreviewDisplayMode(DisplayMode::FitWidth);
    QCOMPARE(settings.GetText(QStringLiteral("viewer.preview_mode.display_mode")),
             QStringLiteral("fit_width"));
    settings.SetPreviewWheelZooms(true);
    QCOMPARE(settings.GetText(QStringLiteral("mouse.preview_wheel")), QStringLiteral("zoom"));
    settings.SetPreviewAnimationSpeed(1.25);
    QCOMPARE(settings.GetText(QStringLiteral("viewer.preview_mode.animation_speed")),
             QStringLiteral("1.25"));
    settings.SetMaxLogFiles(20);
    QCOMPARE(settings.GetText(QStringLiteral("diagnostics.max_log_files")), QStringLiteral("20"));
    settings.SetShowDebugOverlay(true);
    QCOMPARE(settings.GetText(QStringLiteral("diagnostics.show_debug_overlay")),
             QStringLiteral("true"));
    settings.SetKeyboardShortcuts(
        QJsonObject{{QStringLiteral("global"),
                     QJsonObject{{QStringLiteral("quit"), QStringLiteral("Ctrl+W")}}}});
    QCOMPARE(settings.GetText(QStringLiteral("keyboard_shortcuts")),
             QStringLiteral("{\"global\":{\"quit\":\"Ctrl+W\"}}"));
    QVERIFY(settings.GetText(QStringLiteral("no.such.setting")).isEmpty());
}

// What a mouse input does, as settings.json writes it: the name of an action,
// "none", or for the right button "context_menu".
static QString MouseText(const Settings& settings, KeyContext mode, MouseInput input)
{
    const std::optional<KeyAction> action = settings.GetMouseAction(mode, input);
    if (action.has_value()) {
        return KeyActionName(*action);
    }
    return input == MouseInput::RightClick ? QStringLiteral("context_menu")
                                           : QStringLiteral("none");
}

void TestSettings::mouse_defaults_asThePlanHasThem()
{
    // docs/project_plan.md, 滑鼠操作 (M26): as 1.0 did, but the click by the
    // reading direction (M26-05; the right half to the next page in 1.0) and
    // the middle button for full screen; written with the plan's names.
    // Nothing for scrolling across, which does nothing, as in 1.0 (M26-08).
    Settings settings(SettingsPath());
    settings.Load();
    QCOMPARE(settings.GetPreviewClickLayout(), ClickLayout::ByReadingDirection);
    QVERIFY(settings.GetPreviewClickToTurn());
    for (const KeyContext mode : {KeyContext::PreviewMode, KeyContext::ReadingMode}) {
        QCOMPARE(MouseText(settings, mode, MouseInput::DoubleClick),
                 QStringLiteral("toggle_fullscreen"));
        QCOMPARE(MouseText(settings, mode, MouseInput::MiddleClick),
                 QStringLiteral("toggle_fullscreen"));
        QCOMPARE(MouseText(settings, mode, MouseInput::RightClick), QStringLiteral("context_menu"));
        QCOMPARE(MouseText(settings, mode, MouseInput::BackButton), QStringLiteral("go_back"));
        QCOMPARE(MouseText(settings, mode, MouseInput::ForwardButton), QStringLiteral("none"));
    }

    QVERIFY(settings.Save());
    const QJsonObject expected = QJsonDocument::fromJson(R"({
        "preview_wheel": "turn_page",
        "preview_click_to_turn": true,
        "preview_click_layout": "by_reading_direction",
        "preview_double_click": "toggle_fullscreen",
        "preview_middle_click": "toggle_fullscreen",
        "preview_right_click": "context_menu",
        "preview_back_button": "go_back",
        "preview_forward_button": "none",
        "reading_double_click": "toggle_fullscreen",
        "reading_middle_click": "toggle_fullscreen",
        "reading_right_click": "context_menu",
        "reading_back_button": "go_back",
        "reading_forward_button": "none"
    })")
                                     .object();
    QCOMPARE(ReadSettingsFile().value(QStringLiteral("mouse")).toObject(), expected);
}

void TestSettings::mouse_setters_thenSaveAndLoad_keepTheValues()
{
    // Actions of the mode and global ones, none, and an action for the right
    // button instead of the context menu.
    {
        Settings settings(SettingsPath());
        settings.Load();
        settings.SetPreviewClickLayout(ClickLayout::AnywhereNext);
        settings.SetMouseAction(KeyContext::PreviewMode, MouseInput::DoubleClick,
                                KeyAction::NextImage);
        settings.SetMouseAction(KeyContext::PreviewMode, MouseInput::MiddleClick, std::nullopt);
        settings.SetMouseAction(KeyContext::PreviewMode, MouseInput::RightClick,
                                KeyAction::LeaveMode);
        settings.SetMouseAction(KeyContext::PreviewMode, MouseInput::BackButton,
                                KeyAction::PreviousImage);
        settings.SetMouseAction(KeyContext::PreviewMode, MouseInput::ForwardButton,
                                KeyAction::NextImage);
        settings.SetMouseAction(KeyContext::ReadingMode, MouseInput::DoubleClick, std::nullopt);
        settings.SetMouseAction(KeyContext::ReadingMode, MouseInput::MiddleClick,
                                KeyAction::ScrollToTop);
        settings.SetMouseAction(KeyContext::ReadingMode, MouseInput::RightClick, KeyAction::Quit);
        settings.SetMouseAction(KeyContext::ReadingMode, MouseInput::BackButton, std::nullopt);
        settings.SetMouseAction(KeyContext::ReadingMode, MouseInput::ForwardButton,
                                KeyAction::GoForward);
        QVERIFY(settings.Save());
    }

    Settings settings(SettingsPath());
    const Settings::LoadResult result = settings.Load();
    QVERIFY2(result.warnings.isEmpty(), qPrintable(result.warnings.join(QLatin1Char('\n'))));
    QCOMPARE(settings.GetPreviewClickLayout(), ClickLayout::AnywhereNext);
    QCOMPARE(MouseText(settings, KeyContext::PreviewMode, MouseInput::DoubleClick),
             QStringLiteral("next_image"));
    QCOMPARE(MouseText(settings, KeyContext::PreviewMode, MouseInput::MiddleClick),
             QStringLiteral("none"));
    QCOMPARE(MouseText(settings, KeyContext::PreviewMode, MouseInput::RightClick),
             QStringLiteral("leave_mode"));
    QCOMPARE(MouseText(settings, KeyContext::PreviewMode, MouseInput::BackButton),
             QStringLiteral("previous_image"));
    QCOMPARE(MouseText(settings, KeyContext::PreviewMode, MouseInput::ForwardButton),
             QStringLiteral("next_image"));
    QCOMPARE(MouseText(settings, KeyContext::ReadingMode, MouseInput::DoubleClick),
             QStringLiteral("none"));
    QCOMPARE(MouseText(settings, KeyContext::ReadingMode, MouseInput::MiddleClick),
             QStringLiteral("scroll_to_top"));
    QCOMPARE(MouseText(settings, KeyContext::ReadingMode, MouseInput::RightClick),
             QStringLiteral("quit"));
    QCOMPARE(MouseText(settings, KeyContext::ReadingMode, MouseInput::BackButton),
             QStringLiteral("none"));
    QCOMPARE(MouseText(settings, KeyContext::ReadingMode, MouseInput::ForwardButton),
             QStringLiteral("go_forward"));
}

void TestSettings::clickLayout_eachLayout_savedAndLoaded_data()
{
    QTest::addColumn<ClickLayout>("layout");
    QTest::addColumn<bool>("click_to_turn");
    QTest::addColumn<QString>("written_layout");

    QTest::newRow("by the reading direction")
        << ClickLayout::ByReadingDirection << true << QStringLiteral("by_reading_direction");
    QTest::newRow("anywhere next")
        << ClickLayout::AnywhereNext << true << QStringLiteral("anywhere_next");
    // 1.0's switch off; the layout as it was, the one set first.
    QTest::newRow("none") << ClickLayout::None << false << QStringLiteral("anywhere_next");
}

void TestSettings::clickLayout_eachLayout_savedAndLoaded()
{
    QFETCH(ClickLayout, layout);
    QFETCH(bool, click_to_turn);
    QFETCH(QString, written_layout);

    {
        Settings settings(SettingsPath());
        settings.Load();
        settings.SetPreviewClickLayout(ClickLayout::AnywhereNext);
        settings.SetPreviewClickLayout(layout);
        QVERIFY(settings.Save());
    }
    const QJsonObject mouse = ReadSettingsFile().value(QStringLiteral("mouse")).toObject();
    QCOMPARE(mouse.value(QStringLiteral("preview_click_to_turn")), QJsonValue(click_to_turn));
    QCOMPARE(mouse.value(QStringLiteral("preview_click_layout")).toString(), written_layout);

    Settings settings(SettingsPath());
    settings.Load();
    QCOMPARE(settings.GetPreviewClickLayout(), layout);
    QCOMPARE(settings.GetPreviewClickToTurn(), click_to_turn);
}

void TestSettings::clickLayout_switchOf1_0_readAsItIs()
{
    // docs/project_plan.md, settings.json (M26): 1.0's switch still says
    // whether clicks turn pages, so that 1.0.x reads it as before and this
    // version what 1.0.x changed.
    // The layout read, and the number of warnings.
    const auto layout_in = [this](const QByteArray& mouse) {
        WriteSettingsFile(R"({"mouse": )" + mouse + "}");
        Settings settings(SettingsPath());
        const Settings::LoadResult result = settings.Load();
        return std::pair(settings.GetPreviewClickLayout(), result.warnings.size());
    };
    const qsizetype none = 0;

    // 1.0's files: by the reading direction (M26-05).
    QCOMPARE(layout_in(R"({"preview_click_to_turn": true})"),
             std::pair(ClickLayout::ByReadingDirection, none));
    QCOMPARE(layout_in(R"({"preview_click_to_turn": false})"), std::pair(ClickLayout::None, none));
    // Another layout chosen, then the switch turned off in 1.0.x: no page
    // turned; on again: that layout.
    QCOMPARE(
        layout_in(R"({"preview_click_to_turn": false, "preview_click_layout": "anywhere_next"})"),
        std::pair(ClickLayout::None, none));
    QCOMPARE(
        layout_in(R"({"preview_click_to_turn": true, "preview_click_layout": "anywhere_next"})"),
        std::pair(ClickLayout::AnywhereNext, none));
}

void TestSettings::arrowKeys_default_rightIsTheNextPage()
{
    // M26.5 (設計重點 3.4): → the next page whatever the reading direction,
    // as since 1.0; in viewer, with the reading direction.
    Settings settings(SettingsPath());
    settings.Load();
    QCOMPARE(settings.GetArrowKeyTurn(), ArrowKeyTurn::RightNext);
    QVERIFY(settings.Save());
    const QJsonObject viewer = ReadSettingsFile().value(QStringLiteral("viewer")).toObject();
    QCOMPARE(viewer.value(QStringLiteral("arrow_keys")).toString(), QStringLiteral("right_next"));
}

void TestSettings::arrowKeys_eachSetting_savedAndLoaded_data()
{
    QTest::addColumn<ArrowKeyTurn>("turn");
    QTest::addColumn<QString>("written");

    QTest::newRow("right next") << ArrowKeyTurn::RightNext << QStringLiteral("right_next");
    QTest::newRow("left next") << ArrowKeyTurn::LeftNext << QStringLiteral("left_next");
    QTest::newRow("by the reading direction")
        << ArrowKeyTurn::ByReadingDirection << QStringLiteral("by_reading_direction");
}

void TestSettings::arrowKeys_eachSetting_savedAndLoaded()
{
    QFETCH(ArrowKeyTurn, turn);
    QFETCH(QString, written);

    {
        Settings settings(SettingsPath());
        settings.Load();
        settings.SetArrowKeyTurn(ArrowKeyTurn::LeftNext);  // another one first
        settings.SetArrowKeyTurn(turn);
        QVERIFY(settings.Save());
    }
    const QJsonObject viewer = ReadSettingsFile().value(QStringLiteral("viewer")).toObject();
    QCOMPARE(viewer.value(QStringLiteral("arrow_keys")).toString(), written);

    Settings settings(SettingsPath());
    const Settings::LoadResult result = settings.Load();
    QVERIFY2(result.warnings.isEmpty(), qPrintable(result.warnings.join(QLatin1Char('\n'))));
    QCOMPARE(settings.GetArrowKeyTurn(), turn);
}

void TestSettings::arrowKeys_unknownValue_usesTheDefault()
{
    // Not one of the three (a typo, a later version's, not a name): the
    // default, with a warning that names it.
    for (const QByteArray& value :
         {QByteArray(R"("up_next")"), QByteArray(R"("")"), QByteArray("1"), QByteArray("null")}) {
        WriteSettingsFile(R"({"viewer": {"arrow_keys": )" + value + "}}");
        Settings settings(SettingsPath());
        const Settings::LoadResult result = settings.Load();
        QCOMPARE(settings.GetArrowKeyTurn(), ArrowKeyTurn::RightNext);
        QCOMPARE(result.warnings.size(), 1);
        QVERIFY2(result.warnings.first().contains(QStringLiteral("viewer.arrow_keys")),
                 qPrintable(result.warnings.first()));
    }
}

void TestSettings::shrinkOnly_set_savedAndLoaded()
{
    // M27 (設計重點 1): in viewer, as the preview and reading modes share it.
    {
        Settings settings(SettingsPath());
        settings.Load();
        settings.SetShrinkOnly(true);
        QVERIFY(settings.Save());
    }
    const QJsonObject viewer = ReadSettingsFile().value(QStringLiteral("viewer")).toObject();
    QCOMPARE(viewer.value(QStringLiteral("shrink_only")), QJsonValue(true));

    Settings settings(SettingsPath());
    const Settings::LoadResult result = settings.Load();
    QVERIFY2(result.warnings.isEmpty(), qPrintable(result.warnings.join(QLatin1Char('\n'))));
    QVERIFY(settings.GetShrinkOnly());
    settings.SetShrinkOnly(false);
    QVERIFY(!settings.GetShrinkOnly());
}

void TestSettings::shrinkOnly_notABool_usesTheDefault()
{
    // Not true or false: the default, with a warning that names it.
    for (const QByteArray& value : {QByteArray(R"("yes")"), QByteArray("1"), QByteArray("null")}) {
        WriteSettingsFile(R"({"viewer": {"shrink_only": )" + value + "}}");
        Settings settings(SettingsPath());
        const Settings::LoadResult result = settings.Load();
        QVERIFY(!settings.GetShrinkOnly());
        QCOMPARE(result.warnings.size(), 1);
        QVERIFY2(result.warnings.first().contains(QStringLiteral("viewer.shrink_only")),
                 qPrintable(result.warnings.first()));
    }
}

void TestSettings::pageBackground_each_savedAndLoaded_data()
{
    QTest::addColumn<int>("kind");
    QTest::addColumn<QColor>("custom");
    QTest::addColumn<QString>("written");

    using Kind = PageBackground::Kind;
    QTest::newRow("theme") << static_cast<int>(Kind::Theme) << QColor() << QStringLiteral("theme");
    QTest::newRow("black") << static_cast<int>(Kind::Black) << QColor() << QStringLiteral("black");
    QTest::newRow("white") << static_cast<int>(Kind::White) << QColor() << QStringLiteral("white");
    QTest::newRow("gray") << static_cast<int>(Kind::Gray) << QColor() << QStringLiteral("gray");
    QTest::newRow("custom") << static_cast<int>(Kind::Custom) << QColor(0x33, 0x66, 0x99)
                            << QStringLiteral("#336699");
}

void TestSettings::pageBackground_each_savedAndLoaded()
{
    // M27 (設計重點 2): in viewer, as the preview and reading modes share
    // it; a colour of its own as #rrggbb.
    QFETCH(int, kind);
    QFETCH(QColor, custom);
    QFETCH(QString, written);
    const PageBackground background{.kind = static_cast<PageBackground::Kind>(kind),
                                    .custom = custom};
    {
        Settings settings(SettingsPath());
        settings.Load();
        settings.SetPageBackground(PageBackground{.kind = PageBackground::Kind::White});
        settings.SetPageBackground(background);
        QVERIFY(settings.Save());
    }
    const QJsonObject viewer = ReadSettingsFile().value(QStringLiteral("viewer")).toObject();
    QCOMPARE(viewer.value(QStringLiteral("background")).toString(), written);

    Settings settings(SettingsPath());
    const Settings::LoadResult result = settings.Load();
    QVERIFY2(result.warnings.isEmpty(), qPrintable(result.warnings.join(QLatin1Char('\n'))));
    QCOMPARE(settings.GetPageBackground(), background);
}

void TestSettings::pageBackground_upperCaseColour_readAsTheColour()
{
    // Typed in the file by hand.
    WriteSettingsFile(R"({"viewer": {"background": "#33AA99"}})");
    Settings settings(SettingsPath());
    const Settings::LoadResult result = settings.Load();
    QVERIFY2(result.warnings.isEmpty(), qPrintable(result.warnings.join(QLatin1Char('\n'))));
    QCOMPARE(settings.GetPageBackground(), (PageBackground{.kind = PageBackground::Kind::Custom,
                                                           .custom = QColor(0x33, 0xAA, 0x99)}));
}

void TestSettings::pageBackground_unknownValue_usesTheDefault()
{
    // Not a name or #rrggbb (another colour name, too few or many digits,
    // not hexadecimal, not a string): the theme's, with a warning that names
    // it.
    for (const QByteArray& value :
         {QByteArray(R"("blue")"), QByteArray(R"("#12345")"), QByteArray(R"("#1234567")"),
          QByteArray(R"("#GG0000")"), QByteArray(R"("336699")"), QByteArray(R"("")"),
          QByteArray("1"), QByteArray("null")}) {
        WriteSettingsFile(R"({"viewer": {"background": )" + value + "}}");
        Settings settings(SettingsPath());
        const Settings::LoadResult result = settings.Load();
        QCOMPARE(settings.GetPageBackground(), PageBackground{});
        QCOMPARE(result.warnings.size(), 1);
        QVERIFY2(result.warnings.first().contains(QStringLiteral("viewer.background")),
                 qPrintable(result.warnings.first()));
    }
}

void TestSettings::autoRotation_each_savedAndLoaded_data()
{
    QTest::addColumn<AutoRotation>("rotation");
    QTest::addColumn<QString>("written");

    QTest::newRow("none") << AutoRotation::None << QStringLiteral("none");
    QTest::newRow("clockwise") << AutoRotation::Clockwise << QStringLiteral("clockwise");
    QTest::newRow("counterclockwise")
        << AutoRotation::Counterclockwise << QStringLiteral("counterclockwise");
}

void TestSettings::autoRotation_each_savedAndLoaded()
{
    // M27 (設計重點 3): the preview mode's.
    QFETCH(AutoRotation, rotation);
    QFETCH(QString, written);
    {
        Settings settings(SettingsPath());
        settings.Load();
        settings.SetAutoRotation(AutoRotation::Counterclockwise);  // another one first
        settings.SetAutoRotation(rotation);
        QVERIFY(settings.Save());
    }
    const QJsonObject preview = ReadSettingsFile()
                                    .value(QStringLiteral("viewer"))
                                    .toObject()
                                    .value(QStringLiteral("preview_mode"))
                                    .toObject();
    QCOMPARE(preview.value(QStringLiteral("auto_rotate")).toString(), written);

    Settings settings(SettingsPath());
    const Settings::LoadResult result = settings.Load();
    QVERIFY2(result.warnings.isEmpty(), qPrintable(result.warnings.join(QLatin1Char('\n'))));
    QCOMPARE(settings.GetAutoRotation(), rotation);
}

void TestSettings::autoRotation_unknownValue_usesTheDefault()
{
    // Not one of the three (a typo, an angle, not a name): not turned, with
    // a warning that names it.
    for (const QByteArray& value :
         {QByteArray(R"("right")"), QByteArray(R"("")"), QByteArray("90"), QByteArray("null")}) {
        WriteSettingsFile(R"({"viewer": {"preview_mode": {"auto_rotate": )" + value + "}}}");
        Settings settings(SettingsPath());
        const Settings::LoadResult result = settings.Load();
        QCOMPARE(settings.GetAutoRotation(), AutoRotation::None);
        QCOMPARE(result.warnings.size(), 1);
        QVERIFY2(
            result.warnings.first().contains(QStringLiteral("viewer.preview_mode.auto_rotate")),
            qPrintable(result.warnings.first()));
    }
}

void TestSettings::widePageRatio_set_savedInHundredthsInTheRange_data()
{
    QTest::addColumn<double>("ratio");
    QTest::addColumn<double>("saved");

    QTest::newRow("1.30") << 1.3 << 1.3;
    QTest::newRow("lowest") << 1.0 << 1.0;
    QTest::newRow("highest") << 2.0 << 2.0;
    QTest::newRow("1.234") << 1.234 << 1.23;
    QTest::newRow("1.236") << 1.236 << 1.24;
    QTest::newRow("1.999") << 1.999 << 2.0;
    QTest::newRow("below") << 0.5 << 1.0;
    QTest::newRow("negative") << -1.0 << 1.0;
    QTest::newRow("above") << 2.5 << 2.0;
    QTest::newRow("huge") << 1e300 << 2.0;
    QTest::newRow("infinite") << qInf() << 2.0;
    QTest::newRow("not a number") << qQNaN() << 1.0;  // the default
}

void TestSettings::widePageRatio_set_savedInHundredthsInTheRange()
{
    // M27 (設計重點 4): viewer.double_page.wide_page_ratio, width ÷ height,
    // 1.00-2.00 to two decimals: out of the range, the nearest bound.
    QFETCH(double, ratio);
    QFETCH(double, saved);
    {
        Settings settings(SettingsPath());
        settings.Load();
        settings.SetDoublePageWidePageRatio(1.5);  // another one first
        settings.SetDoublePageWidePageRatio(ratio);
        QCOMPARE(settings.GetDoublePageWidePageRatio(), saved);
        QVERIFY(settings.Save());
    }
    const QJsonObject double_page = ReadSettingsFile()
                                        .value(QStringLiteral("viewer"))
                                        .toObject()
                                        .value(QStringLiteral("double_page"))
                                        .toObject();
    QCOMPARE(double_page.value(QStringLiteral("wide_page_ratio")), QJsonValue(saved));

    Settings settings(SettingsPath());
    const Settings::LoadResult result = settings.Load();
    QVERIFY2(result.warnings.isEmpty(), qPrintable(result.warnings.join(QLatin1Char('\n'))));
    QCOMPARE(settings.GetDoublePageWidePageRatio(), saved);
}

void TestSettings::widePageRatio_outOfRangeInTheFile_theNearestBound_data()
{
    QTest::addColumn<QByteArray>("value");
    QTest::addColumn<double>("ratio");

    QTest::newRow("in the range") << QByteArray("1.25") << 1.25;
    QTest::newRow("whole") << QByteArray("2") << 2.0;
    QTest::newRow("three decimals") << QByteArray("1.234") << 1.23;
    QTest::newRow("below") << QByteArray("0.5") << 1.0;
    QTest::newRow("zero") << QByteArray("0") << 1.0;
    QTest::newRow("negative") << QByteArray("-3") << 1.0;
    QTest::newRow("above") << QByteArray("2.5") << 2.0;
    QTest::newRow("huge") << QByteArray("1e300") << 2.0;
}

void TestSettings::widePageRatio_outOfRangeInTheFile_theNearestBound()
{
    // M27 (設計重點 4): a number out of the range, typed in settings.json, is
    // taken as the nearest bound, not the default: no warning.
    QFETCH(QByteArray, value);
    QFETCH(double, ratio);
    WriteSettingsFile(R"({"viewer": {"double_page": {"wide_page_ratio": )" + value + "}}}");
    Settings settings(SettingsPath());
    const Settings::LoadResult result = settings.Load();
    QVERIFY2(result.warnings.isEmpty(), qPrintable(result.warnings.join(QLatin1Char('\n'))));
    QCOMPARE(settings.GetDoublePageWidePageRatio(), ratio);
}

void TestSettings::widePageRatio_notANumber_usesTheDefault()
{
    // Not a number: 1.00, with a warning that names it.
    for (const QByteArray& value :
         {QByteArray(R"("1.5")"), QByteArray("true"), QByteArray("null"), QByteArray("[1.5]")}) {
        WriteSettingsFile(R"({"viewer": {"double_page": {"wide_page_ratio": )" + value + "}}}");
        Settings settings(SettingsPath());
        const Settings::LoadResult result = settings.Load();
        QCOMPARE(settings.GetDoublePageWidePageRatio(), 1.0);
        QCOMPARE(result.warnings.size(), 1);
        QVERIFY2(
            result.warnings.first().contains(QStringLiteral("viewer.double_page.wide_page_ratio")),
            qPrintable(result.warnings.first()));
    }
}

void TestSettings::previousFolderPage_each_savedAndLoaded_data()
{
    QTest::addColumn<PreviousFolderPage>("page");
    QTest::addColumn<QString>("written");

    QTest::newRow("first page") << PreviousFolderPage::FirstPage << QStringLiteral("first_page");
    QTest::newRow("last page") << PreviousFolderPage::LastPage << QStringLiteral("last_page");
}

void TestSettings::previousFolderPage_each_savedAndLoaded()
{
    // M27-01: shared by the preview and the reading modes, beside
    // at_last_page, whose words it has.
    QFETCH(PreviousFolderPage, page);
    QFETCH(QString, written);
    {
        Settings settings(SettingsPath());
        settings.Load();
        settings.SetPreviousFolderPage(PreviousFolderPage::LastPage);  // another one first
        settings.SetPreviousFolderPage(page);
        QVERIFY(settings.Save());
    }
    const QJsonObject preview = ReadSettingsFile()
                                    .value(QStringLiteral("viewer"))
                                    .toObject()
                                    .value(QStringLiteral("preview_mode"))
                                    .toObject();
    QCOMPARE(preview.value(QStringLiteral("previous_folder_page")).toString(), written);

    Settings settings(SettingsPath());
    const Settings::LoadResult result = settings.Load();
    QVERIFY2(result.warnings.isEmpty(), qPrintable(result.warnings.join(QLatin1Char('\n'))));
    QCOMPARE(settings.GetPreviousFolderPage(), page);
}

void TestSettings::previousFolderPage_unknownValue_usesTheDefault()
{
    // Not one of the two (at_last_page's others, a number, not a name): the
    // first page, as before M27-01, with a warning that names it.
    for (const QByteArray& value :
         {QByteArray(R"("stay")"), QByteArray(R"("last")"), QByteArray("1"), QByteArray("null")}) {
        WriteSettingsFile(R"({"viewer": {"preview_mode": {"previous_folder_page": )" + value +
                          "}}}");
        Settings settings(SettingsPath());
        const Settings::LoadResult result = settings.Load();
        QCOMPARE(settings.GetPreviousFolderPage(), PreviousFolderPage::FirstPage);
        QCOMPARE(result.warnings.size(), 1);
        QVERIFY2(result.warnings.first().contains(
                     QStringLiteral("viewer.preview_mode.previous_folder_page")),
                 qPrintable(result.warnings.first()));
    }
}

void TestSettings::mouseAction_notOfTheModeOrUnknown_usesTheDefault()
{
    // An action of another mode (the top is the reading mode's, rotating the
    // preview mode's, selecting all and opening the thumbnails'), a name not
    // known, "none" for the right button (it has the context menu instead),
    // the context menu for another: each the default, with a warning.
    WriteSettingsFile(R"({"mouse": {
        "preview_click_layout": "none",
        "preview_double_click": "scroll_to_top",
        "preview_middle_click": "select_all",
        "preview_right_click": "none",
        "preview_back_button": "fly",
        "preview_forward_button": "context_menu",
        "reading_double_click": "rotate_clockwise",
        "reading_middle_click": 5,
        "reading_right_click": "",
        "reading_back_button": "open_selected",
        "reading_forward_button": null
    }})");
    Settings settings(SettingsPath());
    const Settings::LoadResult result = settings.Load();

    QCOMPARE(settings.GetPreviewClickLayout(), ClickLayout::ByReadingDirection);
    for (const KeyContext mode : {KeyContext::PreviewMode, KeyContext::ReadingMode}) {
        QCOMPARE(MouseText(settings, mode, MouseInput::DoubleClick),
                 QStringLiteral("toggle_fullscreen"));
        QCOMPARE(MouseText(settings, mode, MouseInput::MiddleClick),
                 QStringLiteral("toggle_fullscreen"));
        QCOMPARE(MouseText(settings, mode, MouseInput::RightClick), QStringLiteral("context_menu"));
        QCOMPARE(MouseText(settings, mode, MouseInput::BackButton), QStringLiteral("go_back"));
        QCOMPARE(MouseText(settings, mode, MouseInput::ForwardButton), QStringLiteral("none"));
    }

    const QString warnings = result.warnings.join(QLatin1Char('\n'));
    QCOMPARE(result.warnings.size(), 11);
    for (const char* key :
         {"mouse.preview_click_layout", "mouse.preview_double_click", "mouse.preview_middle_click",
          "mouse.preview_right_click", "mouse.preview_back_button", "mouse.preview_forward_button",
          "mouse.reading_double_click", "mouse.reading_middle_click", "mouse.reading_right_click",
          "mouse.reading_back_button", "mouse.reading_forward_button"}) {
        QVERIFY2(warnings.contains(QLatin1String(key)), qPrintable(warnings));
    }
}

void TestSettings::mouseAction_globalAndAnimationActions_stayTheModes()
{
    // M26.5 (設計重點 4.8): zooming and the folders, global, and the
    // animation's group were the preview and the reading mode's actions; set
    // for a mouse input before, they stay, read and written as they were.
    WriteSettingsFile(R"({"mouse": {
        "preview_double_click": "zoom_in",
        "preview_middle_click": "toggle_animation",
        "preview_right_click": "next_frame",
        "preview_back_button": "previous_folder",
        "preview_forward_button": "next_folder",
        "reading_double_click": "zoom_out",
        "reading_middle_click": "speed_up_animation",
        "reading_right_click": "toggle_animation_loop",
        "reading_back_button": "previous_folder",
        "reading_forward_button": "next_folder"
    }})");
    const QJsonObject written = ReadSettingsFile().value(QStringLiteral("mouse")).toObject();
    {
        Settings settings(SettingsPath());
        const Settings::LoadResult result = settings.Load();
        QVERIFY2(result.warnings.isEmpty(), qPrintable(result.warnings.join(QLatin1Char('\n'))));
        QCOMPARE(MouseText(settings, KeyContext::PreviewMode, MouseInput::DoubleClick),
                 QStringLiteral("zoom_in"));
        QCOMPARE(MouseText(settings, KeyContext::PreviewMode, MouseInput::MiddleClick),
                 QStringLiteral("toggle_animation"));
        QCOMPARE(MouseText(settings, KeyContext::ReadingMode, MouseInput::RightClick),
                 QStringLiteral("toggle_animation_loop"));
        QCOMPARE(MouseText(settings, KeyContext::ReadingMode, MouseInput::ForwardButton),
                 QStringLiteral("next_folder"));
        QVERIFY(settings.Save());
    }
    const QJsonObject saved = ReadSettingsFile().value(QStringLiteral("mouse")).toObject();
    for (auto it = written.begin(); it != written.end(); ++it) {
        QCOMPARE(saved.value(it.key()), it.value());
    }

    // Set as the mouse tab sets them.
    Settings settings(SettingsPath());
    settings.Load();
    settings.SetMouseAction(KeyContext::PreviewMode, MouseInput::DoubleClick,
                            KeyAction::ResetAnimationSpeed);
    settings.SetMouseAction(KeyContext::ReadingMode, MouseInput::DoubleClick, KeyAction::ZoomIn);
    QCOMPARE(MouseText(settings, KeyContext::PreviewMode, MouseInput::DoubleClick),
             QStringLiteral("reset_animation_speed"));
    QCOMPARE(MouseText(settings, KeyContext::ReadingMode, MouseInput::DoubleClick),
             QStringLiteral("zoom_in"));
}

void TestSettings::setMouseAction_actionOfAnotherMode_setsTheDefault()
{
    // As loading would read it.
    Settings settings(SettingsPath());
    settings.Load();
    settings.SetMouseAction(KeyContext::PreviewMode, MouseInput::MiddleClick, KeyAction::NextImage);
    settings.SetMouseAction(KeyContext::PreviewMode, MouseInput::MiddleClick,
                            KeyAction::ScrollToTop);  // the reading mode's
    QCOMPARE(MouseText(settings, KeyContext::PreviewMode, MouseInput::MiddleClick),
             QStringLiteral("toggle_fullscreen"));
    settings.SetMouseAction(KeyContext::ReadingMode, MouseInput::ForwardButton,
                            KeyAction::GoForward);
    settings.SetMouseAction(KeyContext::ReadingMode, MouseInput::ForwardButton,
                            KeyAction::SelectAll);  // the thumbnails'
    QCOMPARE(MouseText(settings, KeyContext::ReadingMode, MouseInput::ForwardButton),
             QStringLiteral("none"));

    // The thumbnail mode has no mouse settings: nothing set, nothing written.
    settings.SetMouseAction(KeyContext::ThumbnailMode, MouseInput::MiddleClick,
                            KeyAction::SelectAll);
    QCOMPARE(MouseText(settings, KeyContext::ThumbnailMode, MouseInput::MiddleClick),
             QStringLiteral("none"));
    QVERIFY(settings.Save());
    const QJsonObject mouse = ReadSettingsFile().value(QStringLiteral("mouse")).toObject();
    QCOMPARE(mouse.size(), 13);  // the wheel, the click (two), five inputs a mode
    QVERIFY(!mouse.contains(QStringLiteral("thumbnail_middle_click")));
}

void TestSettings::load_fileIsAFolder_saveRefusedIsTold()
{
    // Not read, and not written over: the window tells (docs/milestones/
    // M31-bug-fixes.md).
    QVERIFY(QDir().mkpath(SettingsPath()));
    Settings settings(SettingsPath());
    settings.Load();
    QVERIFY(settings.IsSaveRefused());
    Settings fine(dir_->filePath(QStringLiteral("other.json")));
    fine.Load();
    QVERIFY(!fine.IsSaveRefused());
}

}  // namespace tsuzuku

QTEST_GUILESS_MAIN(tsuzuku::TestSettings)
#include "test_Settings.moc"
