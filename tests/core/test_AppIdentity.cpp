#include <QCoreApplication>
#include <QFile>
#include <QGuiApplication>
#include <QHash>
#include <QStringList>
#include <QTest>

#include "core/AppIdentity.h"
#include "vfs/VfsNode.h"

namespace tsuzuku {

namespace {

// The Linux .desktop file of the application ID (resources/linux), its
// "Key=value" lines; empty when there is none.
QStringList DesktopFileLines()
{
    QFile file(QStringLiteral(TSUZUKU_SOURCE_DIR "/resources/linux/%1.desktop")
                   .arg(QLatin1String(kAppId)));
    if (!file.open(QIODevice::ReadOnly)) {
        return {};
    }
    return QString::fromUtf8(file.readAll()).split(QLatin1Char('\n'));
}

QString Value(const QStringList& lines, const QString& key)
{
    for (const QString& line : lines) {
        if (line.startsWith(key + QLatin1Char('='))) {
            return line.mid(key.size() + 1).trimmed();
        }
    }
    return {};
}

}  // namespace

class TestAppIdentity : public QObject {
    Q_OBJECT

private slots:
    void setAppIdentity_names_areTheProgramsOwn();
    void desktopFile_ofTheAppId_namesTheProgramAndItsIcon();
    void desktopFile_types_coverWhatTheProgramReads();
};

void TestAppIdentity::setAppIdentity_names_areTheProgramsOwn()
{
    SetAppIdentity();
    // The name decides the standard data locations: never changed.
    QCOMPARE(QCoreApplication::applicationName(), QStringLiteral("Tsuzuku"));
    QCOMPARE(QCoreApplication::applicationVersion(), QStringLiteral(TSUZUKU_VERSION));
    // Wayland's app_id, by which the desktop finds the .desktop file.
    QCOMPARE(QGuiApplication::desktopFileName(), QString::fromLatin1(kAppId));
}

void TestAppIdentity::desktopFile_ofTheAppId_namesTheProgramAndItsIcon()
{
    const QStringList lines = DesktopFileLines();
    QVERIFY2(!lines.isEmpty(), kAppId);
    QCOMPARE(Value(lines, QStringLiteral("Name")), QStringLiteral("Tsuzuku"));
    // The icon installed under the same name (cmake/Install.cmake).
    QCOMPARE(Value(lines, QStringLiteral("Icon")), QString::fromLatin1(kAppId));
    QVERIFY(Value(lines, QStringLiteral("Exec")).startsWith(QStringLiteral("tsuzuku ")));
    QCOMPARE(Value(lines, QStringLiteral("Type")), QStringLiteral("Application"));
}

void TestAppIdentity::desktopFile_types_coverWhatTheProgramReads()
{
    // The MIME types of the extensions the program reads, as freedesktop.org's
    // shared-mime-info names them (with the older names some systems still
    // use). Written out: Qt's own database on Windows lacks the comic
    // archives. A format added to the program fails here until it is added
    // to the table and to the .desktop file.
    const QHash<QString, QStringList> kTypes{
        {QStringLiteral("jpg"), {QStringLiteral("image/jpeg")}},
        {QStringLiteral("jpeg"), {QStringLiteral("image/jpeg")}},
        {QStringLiteral("jpe"), {QStringLiteral("image/jpeg")}},
        {QStringLiteral("jfif"), {QStringLiteral("image/jpeg")}},
        {QStringLiteral("png"), {QStringLiteral("image/png")}},
        {QStringLiteral("gif"), {QStringLiteral("image/gif")}},
        {QStringLiteral("webp"), {QStringLiteral("image/webp")}},
        {QStringLiteral("avif"), {QStringLiteral("image/avif")}},
        {QStringLiteral("jxl"), {QStringLiteral("image/jxl")}},
        {QStringLiteral("tif"), {QStringLiteral("image/tiff")}},
        {QStringLiteral("tiff"), {QStringLiteral("image/tiff")}},
        {QStringLiteral("bmp"), {QStringLiteral("image/bmp")}},
        {QStringLiteral("zip"), {QStringLiteral("application/zip")}},
        {QStringLiteral("cbz"),
         {QStringLiteral("application/vnd.comicbook+zip"), QStringLiteral("application/x-cbz")}},
        {QStringLiteral("rar"),
         {QStringLiteral("application/vnd.rar"), QStringLiteral("application/x-rar")}},
        {QStringLiteral("cbr"),
         {QStringLiteral("application/vnd.comicbook-rar"), QStringLiteral("application/x-cbr")}},
        {QStringLiteral("7z"), {QStringLiteral("application/x-7z-compressed")}},
        {QStringLiteral("cb7"), {QStringLiteral("application/x-cb7")}},
        {QStringLiteral("tar"), {QStringLiteral("application/x-tar")}},
        {QStringLiteral("cbt"), {QStringLiteral("application/x-cbt")}},
    };
    const QStringList listed = Value(DesktopFileLines(), QStringLiteral("MimeType"))
                                   .split(QLatin1Char(';'), Qt::SkipEmptyParts);
    // Not folders: a program listed for inode/directory can become what opens
    // every folder, in place of the file manager, on desktops that set no
    // default for it (M20 code review).
    QVERIFY(!listed.contains(QStringLiteral("inode/directory")));
    for (const QString& extension : ImageExtensions() + ArchiveExtensions()) {
        QVERIFY2(kTypes.contains(extension), qPrintable(extension));
        for (const QString& type : kTypes.value(extension)) {
            QVERIFY2(listed.contains(type), qPrintable(extension + QStringLiteral(": ") + type));
        }
    }
}

}  // namespace tsuzuku

QTEST_MAIN(tsuzuku::TestAppIdentity)
#include "test_AppIdentity.moc"
