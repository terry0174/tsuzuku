#include <memory>

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QTest>

#include "core/Settings.h"

namespace tsuzuku {

class TestSettings : public QObject {
    Q_OBJECT

private slots:
    void init();
    void load_missingFile_usesDefaults();
    void save_thenLoad_keepsValues();
    void save_writesEveryKnownKey();
    void load_invalidValues_useDefaults();
    void load_maxLogFilesOutOfRange_usesDefault_data();
    void load_maxLogFilesOutOfRange_usesDefault();
    void load_logLevel_readsEveryLevel_data();
    void load_logLevel_readsEveryLevel();
    void load_corruptFile_backsUpAndUsesDefaults();
    void load_topLevelNotObject_isTreatedAsCorrupt();
    void load_unreadableFile_refusesToSave();
    void save_withoutLoad_isRefused();
    void save_keepsUnknownKeys();
    void save_createsMissingFolder();
    void save_unwritableLocation_fails();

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

void TestSettings::load_missingFile_usesDefaults()
{
    Settings settings(SettingsPath());
    const Settings::LoadResult result = settings.Load();
    QVERIFY(!result.file_existed);
    QVERIFY(result.backup_file.isEmpty());
    QVERIFY(result.warnings.isEmpty());
    QCOMPARE(settings.GetLanguage(), QStringLiteral("zh-TW"));
    QVERIFY(settings.GetWindowGeometry().isEmpty());
    QCOMPARE(settings.GetLogLevel(), LogLevel::Info);
    QCOMPARE(settings.GetMaxLogFiles(), 10);
}

void TestSettings::save_thenLoad_keepsValues()
{
    const QByteArray geometry("\x01\x00\xd9\xd0 binary", 12);
    {
        Settings settings(SettingsPath());
        settings.Load();
        settings.SetLanguage(QStringLiteral("en"));
        settings.SetWindowGeometry(geometry);
        QString error;
        QVERIFY2(settings.Save(&error), qPrintable(error));
    }
    Settings settings(SettingsPath());
    const Settings::LoadResult result = settings.Load();
    QVERIFY(result.file_existed);
    QVERIFY2(result.warnings.isEmpty(), qPrintable(result.warnings.join(QLatin1Char('\n'))));
    QCOMPARE(settings.GetLanguage(), QStringLiteral("en"));
    QCOMPARE(settings.GetWindowGeometry(), geometry);
}

void TestSettings::save_writesEveryKnownKey()
{
    Settings settings(SettingsPath());
    settings.Load();
    QVERIFY(settings.Save());

    const QJsonObject root = ReadSettingsFile();
    const QJsonObject ui = root.value(QStringLiteral("ui")).toObject();
    const QJsonObject diagnostics = root.value(QStringLiteral("diagnostics")).toObject();
    QCOMPARE(ui.value(QStringLiteral("language")).toString(), QStringLiteral("zh-TW"));
    QVERIFY(ui.contains(QStringLiteral("window_geometry")));
    QCOMPARE(diagnostics.value(QStringLiteral("log_level")).toString(), QStringLiteral("info"));
    QCOMPARE(diagnostics.value(QStringLiteral("max_log_files")).toInt(), 10);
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
    QCOMPARE(settings.GetLanguage(), QStringLiteral("zh-TW"));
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
    QCOMPARE(settings.GetLanguage(), QStringLiteral("zh-TW"));

    // The defaults can be saved again.
    QVERIFY(settings.Save());
    QVERIFY(QFile::exists(SettingsPath()));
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
    QCOMPARE(settings.GetLanguage(), QStringLiteral("zh-TW"));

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

}  // namespace tsuzuku

QTEST_GUILESS_MAIN(tsuzuku::TestSettings)
#include "test_Settings.moc"
