#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>

#include "core/AppPaths.h"

namespace tsuzuku {

class TestAppPaths : public QObject {
    Q_OBJECT

private slots:
    void initTestCase();
    void resolve_withoutPortableIni_usesStandardLocations();
    void resolve_withPortableIni_usesDataFolder();
    void resolve_dataFolderCannotBeCreated_fallsBackToStandard();
    void resolve_portableInUnicodeFolder_works();
    void describe_listsModeAndFolders();
};

namespace {

void CreateFile(const QString& path)
{
    QFile file(path);
    QVERIFY2(file.open(QIODevice::WriteOnly), qPrintable(file.errorString()));
}

}  // namespace

void TestAppPaths::initTestCase()
{
    // Keep the tests away from the real user folders.
    QStandardPaths::setTestModeEnabled(true);
}

void TestAppPaths::resolve_withoutPortableIni_usesStandardLocations()
{
    QTemporaryDir app_dir;
    QVERIFY(app_dir.isValid());

    const AppPaths paths = AppPaths::Resolve(app_dir.path());
    QCOMPARE(paths.GetMode(), AppPaths::Mode::Standard);
    const QString config = QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation);
    QCOMPARE(paths.GetConfigDir(), config);
    QCOMPARE(paths.GetDataDir(), QStandardPaths::writableLocation(QStandardPaths::AppDataLocation));
    QCOMPARE(paths.GetCacheDir(), QStandardPaths::writableLocation(QStandardPaths::CacheLocation));
    QCOMPARE(paths.GetLogDir(),
             QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation) +
                 QStringLiteral("/logs"));
    QCOMPARE(paths.GetSettingsFile(), config + QStringLiteral("/settings.json"));
    QVERIFY(paths.GetPortableFallbackReason().isEmpty());
}

void TestAppPaths::resolve_withPortableIni_usesDataFolder()
{
    QTemporaryDir app_dir;
    QVERIFY(app_dir.isValid());
    CreateFile(app_dir.filePath(QStringLiteral("portable.ini")));

    const AppPaths paths = AppPaths::Resolve(app_dir.path());
    QCOMPARE(paths.GetMode(), AppPaths::Mode::Portable);
    const QString data = app_dir.filePath(QStringLiteral("data"));
    QCOMPARE(paths.GetConfigDir(), data);
    QCOMPARE(paths.GetDataDir(), data);
    QCOMPARE(paths.GetCacheDir(), data + QStringLiteral("/cache"));
    QCOMPARE(paths.GetLogDir(), data + QStringLiteral("/logs"));
    QCOMPARE(paths.GetSettingsFile(), data + QStringLiteral("/settings.json"));
    QVERIFY(QFileInfo(data).isDir());
    QVERIFY(paths.GetPortableFallbackReason().isEmpty());
}

void TestAppPaths::resolve_dataFolderCannotBeCreated_fallsBackToStandard()
{
    QTemporaryDir app_dir;
    QVERIFY(app_dir.isValid());
    CreateFile(app_dir.filePath(QStringLiteral("portable.ini")));
    // A file named "data" keeps the folder from being created.
    CreateFile(app_dir.filePath(QStringLiteral("data")));

    const AppPaths paths = AppPaths::Resolve(app_dir.path());
    QCOMPARE(paths.GetMode(), AppPaths::Mode::Standard);
    QCOMPARE(paths.GetConfigDir(),
             QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation));
    const QString reason = paths.GetPortableFallbackReason();
    QVERIFY(!reason.isEmpty());
    QVERIFY2(reason.contains(QDir::toNativeSeparators(app_dir.filePath(QStringLiteral("data")))),
             qPrintable(reason));
}

void TestAppPaths::resolve_portableInUnicodeFolder_works()
{
    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    const QString app_dir = temp.filePath(QStringLiteral("漫畫 閱讀器"));
    QVERIFY(QDir().mkpath(app_dir));
    CreateFile(app_dir + QStringLiteral("/portable.ini"));

    const AppPaths paths = AppPaths::Resolve(app_dir);
    QCOMPARE(paths.GetMode(), AppPaths::Mode::Portable);
    QCOMPARE(paths.GetConfigDir(), app_dir + QStringLiteral("/data"));
    QVERIFY(QFileInfo(paths.GetConfigDir()).isDir());
}

void TestAppPaths::describe_listsModeAndFolders()
{
    QTemporaryDir app_dir;
    QVERIFY(app_dir.isValid());
    CreateFile(app_dir.filePath(QStringLiteral("portable.ini")));
    const AppPaths paths = AppPaths::Resolve(app_dir.path());

    const QString text = paths.Describe().join(QLatin1Char('\n'));
    QVERIFY2(text.contains(QStringLiteral("portable")), qPrintable(text));
    for (const QString& folder :
         {paths.GetSettingsFile(), paths.GetDataDir(), paths.GetCacheDir(), paths.GetLogDir()}) {
        QVERIFY2(text.contains(QDir::toNativeSeparators(folder)), qPrintable(text));
    }
}

}  // namespace tsuzuku

QTEST_GUILESS_MAIN(tsuzuku::TestAppPaths)
#include "test_AppPaths.moc"
