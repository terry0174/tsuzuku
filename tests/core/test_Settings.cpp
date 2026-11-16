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
    void load_viewerAndUiInvalidValues_useDefaults();
    void load_fontSize_checksRange_data();
    void load_fontSize_checksRange();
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
    QCOMPARE(settings.GetFontSize(), 0);
    QCOMPARE(settings.GetTheme(), ThemePreference::Dark);
    QCOMPARE(settings.GetThumbnailSize(), 200);
    QCOMPARE(settings.GetMaxImageMegapixels(), 100);
    QCOMPARE(settings.GetThreadCount(), 0);
    QCOMPARE(settings.GetSortOptions(), SortOptions{});
    QVERIFY(settings.GetLastLocation().host.isEmpty());
    QVERIFY(settings.GetKeyboardShortcuts().isEmpty());
}

void TestSettings::save_thenLoad_keepsValues()
{
    const QByteArray geometry("\x01\x00\xd9\xd0 binary", 12);
    {
        Settings settings(SettingsPath());
        settings.Load();
        settings.SetLanguage(QStringLiteral("en"));
        settings.SetWindowGeometry(geometry);
        settings.SetSortOptions(SortOptions{SortKey::Modified, true});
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
    QCOMPARE(settings.GetSortOptions(), (SortOptions{SortKey::Modified, true}));
    QCOMPARE(settings.GetLastLocation(), (VfsPath{QStringLiteral("D:/漫畫/作品A"), QString()}));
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
    QCOMPARE(ui.value(QStringLiteral("font_size")).toInt(-1), 0);
    QCOMPARE(ui.value(QStringLiteral("theme")).toString(), QStringLiteral("dark"));
    const QJsonObject viewer = root.value(QStringLiteral("viewer")).toObject();
    const QJsonObject sort = viewer.value(QStringLiteral("sort")).toObject();
    QCOMPARE(sort.value(QStringLiteral("key")).toString(), QStringLiteral("name"));
    QCOMPARE(sort.value(QStringLiteral("descending")), QJsonValue(false));
    const QJsonObject last = viewer.value(QStringLiteral("last_location")).toObject();
    QCOMPARE(last.value(QStringLiteral("host")), QJsonValue(QString()));
    QCOMPARE(last.value(QStringLiteral("inner")), QJsonValue(QString()));
    const QJsonObject thumbnails = viewer.value(QStringLiteral("thumbnail_mode")).toObject();
    QCOMPARE(thumbnails.value(QStringLiteral("thumbnail_size")).toInt(), 200);
    const QJsonObject performance = root.value(QStringLiteral("performance")).toObject();
    QCOMPARE(performance.value(QStringLiteral("max_image_megapixels")).toInt(), 100);
    QCOMPARE(performance.value(QStringLiteral("thread_count")).toInt(-1), 0);
    QVERIFY(root.value(QStringLiteral("keyboard_shortcuts")).isObject());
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

void TestSettings::load_viewerAndUiInvalidValues_useDefaults()
{
    WriteSettingsFile(R"({
        "ui": { "font_size": "big", "theme": "blue" },
        "viewer": {
            "sort": { "key": "colour", "descending": "yes" },
            "last_location": { "host": 5, "inner": [] },
            "thumbnail_mode": { "thumbnail_size": 1000 }
        },
        "keyboard_shortcuts": "Ctrl+Q"
    })");
    Settings settings(SettingsPath());
    const Settings::LoadResult result = settings.Load();

    QCOMPARE(settings.GetFontSize(), 0);
    QCOMPARE(settings.GetTheme(), ThemePreference::Dark);
    QCOMPARE(settings.GetSortOptions(), SortOptions{});
    QVERIFY(settings.GetLastLocation().host.isEmpty());
    QCOMPARE(settings.GetThumbnailSize(), 200);
    QVERIFY(settings.GetKeyboardShortcuts().isEmpty());

    const QString warnings = result.warnings.join(QLatin1Char('\n'));
    QCOMPARE(result.warnings.size(), 8);
    for (const char* key : {"ui.font_size", "ui.theme", "viewer.sort.key", "viewer.sort.descending",
                            "viewer.last_location.host", "viewer.last_location.inner",
                            "viewer.thumbnail_mode.thumbnail_size", "keyboard_shortcuts"}) {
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

}  // namespace tsuzuku

QTEST_GUILESS_MAIN(tsuzuku::TestSettings)
#include "test_Settings.moc"
