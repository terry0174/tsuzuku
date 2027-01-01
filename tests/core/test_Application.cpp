#include <memory>
#include <optional>

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QKeySequence>
#include <QScopeGuard>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>

#include "core/Application.h"
#include "core/UiLanguage.h"
#include "diagnostics/Logger.h"

namespace tsuzuku {

class TestApplication : public QObject {
    Q_OBJECT

private slots:
    void initTestCase();
    void cleanupTestCase();
    void init();
    void start_portable_writesSettingsAndLogInDataFolder();
    void start_logStartsWithEnvironment();
    void start_corruptSettings_logsBackupAndWritesDefaults();
    void start_verbose_writesDebugMessages();
    void start_withoutVerbose_skipsDebugMessages();
    void start_unknownOption_isLoggedAndKept();
    void start_defaultLanguage_isTheSystemsLanguage();
    void start_englishLanguage_keepsEnglishTexts();
    void start_simplifiedChineseSystem_installsItsTranslations();
    void installTranslationsOnly_translatesWithoutWritingAnything();
    void installTranslationsOnly_invalidSettings_leavesThem();
    void installTranslations_arrowKeys_shownAsArrows();
    void installTranslations_keyBoxHint_saysToPressTheKeys();
    void installTranslations_qtsOwnTexts_translated();
    void destructor_stopsLogging();

private:
    // A portable installation in a temporary folder, so that nothing is written
    // to the user's folders.
    QString AppDir() const { return dir_->path(); }
    QString DataFile(const QString& name) const
    {
        return dir_->filePath(QStringLiteral("data/") + name);
    }
    static QString ReadFile(const QString& path);

    std::unique_ptr<QTemporaryDir> dir_;
};

void TestApplication::initTestCase()
{
    QStandardPaths::setTestModeEnabled(true);
    // The default language is the system's (M33): the tests' system speaks
    // Traditional Chinese, whatever the machine's.
    SetSystemLanguagesForTesting(QStringList{QStringLiteral("zh-TW")});
}

void TestApplication::cleanupTestCase()
{
    SetSystemLanguagesForTesting(std::nullopt);
}

void TestApplication::init()
{
    dir_ = std::make_unique<QTemporaryDir>();
    QVERIFY(dir_->isValid());
    QFile marker(dir_->filePath(QStringLiteral("portable.ini")));
    QVERIFY(marker.open(QIODevice::WriteOnly));
}

QString TestApplication::ReadFile(const QString& path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        return {};
    }
    return QString::fromUtf8(file.readAll());
}

void TestApplication::start_portable_writesSettingsAndLogInDataFolder()
{
    Application app({QStringLiteral("tsuzuku")}, AppDir());
    app.Start();

    QCOMPARE(app.GetPaths().GetMode(), AppPaths::Mode::Portable);
    QVERIFY(QFile::exists(DataFile(QStringLiteral("settings.json"))));
    QVERIFY(QJsonDocument::fromJson(ReadFile(DataFile(QStringLiteral("settings.json"))).toUtf8())
                .isObject());
    QVERIFY(!app.GetLogFile().isEmpty());
    QCOMPARE(QFileInfo(app.GetLogFile()).absolutePath(),
             QFileInfo(DataFile(QStringLiteral("logs"))).absoluteFilePath());
    QVERIFY(app.GetSettingsBackupFile().isEmpty());
}

void TestApplication::start_logStartsWithEnvironment()
{
    Application app({QStringLiteral("tsuzuku")}, AppDir());
    app.Start();

    const QString log = ReadFile(app.GetLogFile());
    QVERIFY2(log.contains(QStringLiteral("Tsuzuku " TSUZUKU_VERSION)), qPrintable(log));
    QVERIFY2(log.contains(QStringLiteral("libjpeg-turbo")), qPrintable(log));
    QVERIFY2(log.contains(QStringLiteral("Mode: portable")), qPrintable(log));
    QVERIFY2(log.contains(QDir::toNativeSeparators(DataFile(QStringLiteral("logs")))),
             qPrintable(log));
}

void TestApplication::start_corruptSettings_logsBackupAndWritesDefaults()
{
    QVERIFY(QDir().mkpath(dir_->filePath(QStringLiteral("data"))));
    {
        QFile settings(DataFile(QStringLiteral("settings.json")));
        QVERIFY(settings.open(QIODevice::WriteOnly));
        settings.write("{");
    }
    Application app({QStringLiteral("tsuzuku")}, AppDir());
    app.Start();

    const QString backup = app.GetSettingsBackupFile();
    QVERIFY(!backup.isEmpty());
    QCOMPARE(ReadFile(backup), QStringLiteral("{"));
    QVERIFY(QJsonDocument::fromJson(ReadFile(DataFile(QStringLiteral("settings.json"))).toUtf8())
                .isObject());
    const QString log = ReadFile(app.GetLogFile());
    QVERIFY2(log.contains(QStringLiteral("[warning]")), qPrintable(log));
    QVERIFY2(log.contains(QDir::toNativeSeparators(backup)), qPrintable(log));
}

void TestApplication::start_verbose_writesDebugMessages()
{
    Application app({QStringLiteral("tsuzuku"), QStringLiteral("--verbose")}, AppDir());
    app.Start();
    QVERIFY(ReadFile(app.GetLogFile()).contains(QStringLiteral("[debug]")));
}

void TestApplication::start_withoutVerbose_skipsDebugMessages()
{
    Application app({QStringLiteral("tsuzuku")}, AppDir());
    app.Start();
    QVERIFY(!ReadFile(app.GetLogFile()).contains(QStringLiteral("[debug]")));
}

void TestApplication::start_unknownOption_isLoggedAndKept()
{
    Application app({QStringLiteral("tsuzuku"), QStringLiteral("--bogus")}, AppDir());
    app.Start();
    QVERIFY(!app.GetCommandLine().error.isEmpty());
    QVERIFY(ReadFile(app.GetLogFile()).contains(QStringLiteral("bogus")));
}

void TestApplication::start_defaultLanguage_isTheSystemsLanguage()
{
    // docs/milestones/M33-interface-languages.md, 設計重點 1: without a
    // settings file, the system's language.
    {
        Application app({QStringLiteral("tsuzuku")}, AppDir());
        app.Start();
        QCOMPARE(QCoreApplication::translate("CommandLine", "Image, folder or archive to open."),
                 QStringLiteral("要開啟的圖片、資料夾或壓縮檔。"));
        QVERIFY(ReadFile(app.GetLogFile()).contains(QStringLiteral("Interface language: zh-TW")));
        QCOMPARE(app.GetUiLanguage(), QStringLiteral("zh-TW"));  // for the fonts
    }
    SetSystemLanguagesForTesting(QStringList{QStringLiteral("en-US"), QStringLiteral("zh-TW")});
    const auto restore =
        qScopeGuard([] { SetSystemLanguagesForTesting(QStringList{QStringLiteral("zh-TW")}); });
    QVERIFY(QFile::remove(DataFile(QStringLiteral("settings.json"))));
    Application app({QStringLiteral("tsuzuku")}, AppDir());
    app.Start();
    QCOMPARE(QCoreApplication::translate("CommandLine", "Image, folder or archive to open."),
             QStringLiteral("Image, folder or archive to open."));
    QCOMPARE(app.GetUiLanguage(), QStringLiteral("en"));
}

void TestApplication::start_englishLanguage_keepsEnglishTexts()
{
    QVERIFY(QDir().mkpath(dir_->filePath(QStringLiteral("data"))));
    {
        QFile settings(DataFile(QStringLiteral("settings.json")));
        QVERIFY(settings.open(QIODevice::WriteOnly));
        settings.write(R"({ "ui": { "language": "en" } })");
    }
    Application app({QStringLiteral("tsuzuku")}, AppDir());
    app.Start();
    QCOMPARE(QCoreApplication::translate("CommandLine", "Image, folder or archive to open."),
             QStringLiteral("Image, folder or archive to open."));
}

void TestApplication::start_simplifiedChineseSystem_installsItsTranslations()
{
    // docs/milestones/M33-interface-languages.md: the system's Simplified
    // Chinese, Tsuzuku's translation and Qt's.
    SetSystemLanguagesForTesting(
        QStringList{QStringLiteral("zh-Hans-CN"), QStringLiteral("zh-CN")});
    const auto restore =
        qScopeGuard([] { SetSystemLanguagesForTesting(QStringList{QStringLiteral("zh-TW")}); });
    Application app({QStringLiteral("tsuzuku")}, AppDir());
    app.Start();
    QCOMPARE(app.GetUiLanguage(), QStringLiteral("zh-CN"));
    QCOMPARE(QCoreApplication::translate("CommandLine", "Image, folder or archive to open."),
             QStringLiteral("要打开的图片、文件夹或压缩包。"));
    QCOMPARE(QCoreApplication::translate("QPlatformTheme", "OK"), QStringLiteral("确定"));
    // The arrows, as in Traditional Chinese (R3-U02).
    QCOMPARE(QKeySequence(Qt::Key_Left).toString(QKeySequence::NativeText), QStringLiteral("←"));
    // The key boxes' hint, not Qt's 按快捷方式 (R4-U61).
    QCOMPARE(QCoreApplication::translate("QKeySequenceEdit", "Press shortcut"),
             QStringLiteral("按下快捷键"));
}

void TestApplication::installTranslationsOnly_translatesWithoutWritingAnything()
{
    // A start that only says that the running program does not answer
    // (M24): in the interface's language, with no log file and the settings
    // as they are (none here).
    Application app({QStringLiteral("tsuzuku")}, AppDir());
    app.InstallTranslationsOnly();
    QCOMPARE(
        QCoreApplication::translate("SingleInstance", "Tsuzuku is running but not responding."),
        QStringLiteral("Tsuzuku 正在執行，但沒有回應。"));
    QVERIFY(app.GetLogFile().isEmpty());
    QVERIFY(!QFileInfo::exists(DataFile(QStringLiteral("settings.json"))));
    QVERIFY(QDir(DataFile(QStringLiteral("logs"))).entryList(QDir::Files).isEmpty());
}

void TestApplication::installTranslations_arrowKeys_shownAsArrows()
{
    // R3-U02 (M31.5): Qt's Traditional Chinese names the arrow keys 右鍵,
    // 左鍵, 上鍵, 下鍵 (右鍵 is the right mouse button too), in the menus,
    // the shortcuts and the settings. Arrows in Tsuzuku's translation,
    // installed after Qt's so that it is searched first.
    Application app({QStringLiteral("tsuzuku")}, AppDir());
    app.InstallTranslationsOnly();
    const QString down = QKeySequence(Qt::ALT | Qt::Key_Down).toString(QKeySequence::NativeText);
    QVERIFY2(down.endsWith(u'↓'), qPrintable(down));
    QCOMPARE(QKeySequence(Qt::Key_Right).toString(QKeySequence::NativeText), QStringLiteral("→"));
    QCOMPARE(QKeySequence(Qt::Key_Left).toString(QKeySequence::NativeText), QStringLiteral("←"));
    QCOMPARE(QKeySequence(Qt::Key_Up).toString(QKeySequence::NativeText), QStringLiteral("↑"));
}

void TestApplication::installTranslations_keyBoxHint_saysToPressTheKeys()
{
    // docs/milestones/M33-interface-languages.md, R4-U61: Qt's hint of the
    // key boxes of the shortcuts (QKeySequenceEdit) is 點擊快速鍵 in Qt's
    // Traditional Chinese, a click. Tsuzuku's, searched first, says to press
    // the keys.
    Application app({QStringLiteral("tsuzuku")}, AppDir());
    app.InstallTranslationsOnly();
    QCOMPARE(QCoreApplication::translate("QKeySequenceEdit", "Press shortcut"),
             QStringLiteral("按下快速鍵"));
}

void TestApplication::installTranslations_qtsOwnTexts_translated()
{
    // Qt's own texts (the buttons of the message boxes, the file dialogs, the
    // fields' menu) in the language too: Qt's translation was removed again
    // at once (code review, M31.5).
    Application app({QStringLiteral("tsuzuku")}, AppDir());
    app.InstallTranslationsOnly();
    QCOMPARE(QCoreApplication::translate("QPlatformTheme", "OK"), QStringLiteral("確定"));
}

void TestApplication::installTranslationsOnly_invalidSettings_leavesThem()
{
    // The running program's file, which it may be writing: not moved aside
    // by a start that only says that it does not respond (code review).
    QVERIFY(QDir().mkpath(dir_->filePath(QStringLiteral("data"))));
    {
        QFile settings(DataFile(QStringLiteral("settings.json")));
        QVERIFY(settings.open(QIODevice::WriteOnly));
        settings.write("{");
    }
    Application app({QStringLiteral("tsuzuku")}, AppDir());
    app.InstallTranslationsOnly();
    QCOMPARE(ReadFile(DataFile(QStringLiteral("settings.json"))), QStringLiteral("{"));
    QCOMPARE(QDir(dir_->filePath(QStringLiteral("data"))).entryList(QDir::Files),
             QStringList{QStringLiteral("settings.json")});
}

void TestApplication::destructor_stopsLogging()
{
    {
        Application app({QStringLiteral("tsuzuku")}, AppDir());
        app.Start();
        QVERIFY(!Logger::GetCurrentFile().isEmpty());
    }
    QVERIFY(Logger::GetCurrentFile().isEmpty());
}

}  // namespace tsuzuku

QTEST_MAIN(tsuzuku::TestApplication)
#include "test_Application.moc"
