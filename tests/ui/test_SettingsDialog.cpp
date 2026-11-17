#include <QCheckBox>
#include <QComboBox>
#include <QLabel>
#include <QLineEdit>
#include <QSignalSpy>
#include <QSlider>
#include <QSpinBox>
#include <QTabWidget>
#include <QTemporaryDir>
#include <QTest>
#include <QThread>

#include <algorithm>
#include <memory>

#include "core/Settings.h"
#include "ui/SettingsDialog.h"

namespace tsuzuku {

class TestSettingsDialog : public QObject {
    Q_OBJECT

private slots:
    void init();
    void construct_tabs_areAppearanceThumbnailsFileOperationsAndAdvanced();
    void controls_showTheSettings();
    void appearance_changes_areWrittenAndSignalled();
    void thumbnails_changes_areWrittenAndSignalled();
    void fileOperations_changes_areWrittenAndSignalled();
    void advanced_changes_areWrittenAndSignalled();
    void slider_dragging_appliesOnlyOnRelease();
    void slider_keyboard_appliesAtOnce();
    void slider_valueBetweenSteps_isShownUntilMoved();
    void useTrash_off_disablesTheConfirmation();
    void language_other_showsTheRestartNote();
    void fontSize_lowest_isTheSystemSize();

private:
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

    std::unique_ptr<QTemporaryDir> dir_;
    std::unique_ptr<Settings> settings_;
};

void TestSettingsDialog::init()
{
    dir_ = std::make_unique<QTemporaryDir>();
    QVERIFY(dir_->isValid());
    settings_ = std::make_unique<Settings>(dir_->filePath(QStringLiteral("settings.json")));
    settings_->Load();
}

void TestSettingsDialog::construct_tabs_areAppearanceThumbnailsFileOperationsAndAdvanced()
{
    SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"));
    const QTabWidget* tabs = Find<QTabWidget>(dialog, "settingsTabs");
    QVERIFY(tabs != nullptr);
    QStringList names;
    for (int i = 0; i < tabs->count(); ++i) {
        names << tabs->tabText(i);
    }
    QCOMPARE(names, (QStringList{QStringLiteral("&Appearance"), QStringLiteral("&Thumbnails"),
                                 QStringLiteral("&File Operations"), QStringLiteral("A&dvanced")}));
}

void TestSettingsDialog::controls_showTheSettings()
{
    settings_->SetLanguage(QStringLiteral("en"));
    settings_->SetTheme(ThemePreference::Light);
    settings_->SetFontSize(14);
    settings_->SetThumbnailSize(320);
    settings_->SetShowFilenames(false);
    settings_->SetConfirmMoveToTrash(false);
    settings_->SetExternalProgram(QStringLiteral("C:/viewer.exe"));
    settings_->SetReadThreadCount(1);
    settings_->SetThreadCount(6);
    settings_->SetThumbnailMemoryLimitMb(1024);
    settings_->SetUseTrash(false);
    settings_->SetMaxImageMegapixels(500);
    settings_->SetLogLevel(LogLevel::Debug);
    settings_->SetMaxLogFiles(20);
    SettingsDialog dialog(*settings_, QStringLiteral("en"));
    QCOMPARE(Find<QComboBox>(dialog, "languageCombo")->currentData().toString(),
             QStringLiteral("en"));
    QCOMPARE(Find<QComboBox>(dialog, "themeCombo")->currentData().toInt(),
             static_cast<int>(ThemePreference::Light));
    QCOMPARE(Find<QSpinBox>(dialog, "fontSizeSpin")->value(), 14);
    QCOMPARE(Find<QLabel>(dialog, "thumbnailSizeValue")->text(), QStringLiteral("320 pixels"));
    QVERIFY(!Find<QCheckBox>(dialog, "showFilenamesCheck")->isChecked());
    QVERIFY(!Find<QCheckBox>(dialog, "confirmTrashCheck")->isChecked());
    QCOMPARE(Find<QLineEdit>(dialog, "externalProgramEdit")->text(),
             QStringLiteral("C:/viewer.exe"));
    QCOMPARE(Find<QLabel>(dialog, "readThreadsValue")->text(), QStringLiteral("1"));
    QCOMPARE(Find<QLabel>(dialog, "decodeThreadsValue")->text(), QStringLiteral("6"));
    QCOMPARE(Find<QLabel>(dialog, "thumbnailMemoryValue")->text(), QStringLiteral("1024 MB"));
    QVERIFY(!Find<QCheckBox>(dialog, "useTrashCheck")->isChecked());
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
    Find<QSpinBox>(dialog, "fontSizeSpin")->setValue(20);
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
    QCOMPARE(changed.count(), 2);
}

void TestSettingsDialog::fileOperations_changes_areWrittenAndSignalled()
{
    SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"));
    QSignalSpy changed(&dialog, &SettingsDialog::SettingsChanged);
    Find<QCheckBox>(dialog, "confirmTrashCheck")->setChecked(false);
    QVERIFY(!settings_->GetConfirmMoveToTrash());
    QLineEdit* program = Find<QLineEdit>(dialog, "externalProgramEdit");
    program->setText(QStringLiteral("C:/Programs/viewer.exe"));
    emit program->editingFinished();  // written when the typing is done
    QCOMPARE(settings_->GetExternalProgram(), QStringLiteral("C:/Programs/viewer.exe"));
    QCOMPARE(changed.count(), 2);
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
    Find<QSlider>(dialog, "thumbnailMemorySlider")->setValue(6);  // 4096
    QCOMPARE(settings_->GetThumbnailMemoryLimitMb(), 4096);
    Find<QCheckBox>(dialog, "useTrashCheck")->setChecked(false);
    QVERIFY(!settings_->GetUseTrash());
    Find<QSlider>(dialog, "maxMegapixelsSlider")->setValue(0);  // 10
    QCOMPARE(settings_->GetMaxImageMegapixels(), 10);
    Choose(Find<QComboBox>(dialog, "logLevelCombo"), static_cast<int>(LogLevel::Warning));
    QCOMPARE(settings_->GetLogLevel(), LogLevel::Warning);
    Find<QSlider>(dialog, "maxLogFilesSlider")->setValue(6);  // 100
    QCOMPARE(settings_->GetMaxLogFiles(), 100);
    QCOMPARE(changed.count(), 8);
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

void TestSettingsDialog::useTrash_off_disablesTheConfirmation()
{
    SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"));
    QCheckBox* confirm = Find<QCheckBox>(dialog, "confirmTrashCheck");
    QVERIFY(confirm->isEnabled());
    Find<QCheckBox>(dialog, "useTrashCheck")->setChecked(false);
    QVERIFY(!confirm->isEnabled());  // deleting for good always asks
    Find<QCheckBox>(dialog, "useTrashCheck")->setChecked(true);
    QVERIFY(confirm->isEnabled());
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
}

void TestSettingsDialog::fontSize_lowest_isTheSystemSize()
{
    settings_->SetFontSize(12);
    SettingsDialog dialog(*settings_, QStringLiteral("zh-TW"));
    QSpinBox* spin = Find<QSpinBox>(dialog, "fontSizeSpin");
    spin->setValue(spin->minimum());
    QCOMPARE(settings_->GetFontSize(), 0);
    QCOMPARE(spin->text(), QStringLiteral("System"));
    spin->setValue(9);
    QCOMPARE(settings_->GetFontSize(), 9);
}

}  // namespace tsuzuku

QTEST_MAIN(tsuzuku::TestSettingsDialog)
#include "test_SettingsDialog.moc"
