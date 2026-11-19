#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QTest>

#include "ZipWriter.h"
#include "archive/ArchiveFactory.h"

namespace tsuzuku {

using test::WriteZip;
using test::ZipEntry;

namespace {

// A TAR header: "ustar" at offset 257.
QByteArray TarHeader()
{
    QByteArray header(512, '\0');
    header.replace(0, 7, "001.jpg");
    header.replace(257, 6, QByteArray("ustar\0", 6));
    return header;
}

QString WriteFile(const QTemporaryDir& folder, const QString& name, const QByteArray& bytes)
{
    const QString path = folder.filePath(name);
    QFile file(path);
    if (file.open(QIODevice::WriteOnly)) {
        file.write(bytes);
    }
    return path;
}

}  // namespace

// Choosing the reader by the archive's first bytes
// (docs/milestones/M9-zip-cbz.md, 工作項目 2).
class TestArchiveFactory : public QObject {
    Q_OBJECT

private slots:
    void sniff_headers_data();
    void sniff_headers();
    void archiveFormatName_formats_areTheirNames();
    void open_zip_givesAZipReader();
    void open_zipNamedCbr_isStillZip();
    void open_otherFormat_isUnsupportedWithItsName_data();
    void open_otherFormat_isUnsupportedWithItsName();
    void open_textFile_isCorrupt();
    void open_missing_isNotFound();
    void open_folder_isNotAFile();
};

void TestArchiveFactory::sniff_headers_data()
{
    QTest::addColumn<QByteArray>("header");
    QTest::addColumn<ArchiveFormat>("expected");
    QTest::newRow("zip") << WriteZip({ZipEntry{.name = "a.jpg", .data = "x"}})
                         << ArchiveFormat::Zip;
    QTest::newRow("empty zip") << WriteZip({}) << ArchiveFormat::Zip;
    QTest::newRow("spanned zip") << QByteArray("PK\x07\x08PK\x03\x04") << ArchiveFormat::Zip;
    QTest::newRow("rar 4") << QByteArray("Rar!\x1A\x07\x00", 7) << ArchiveFormat::Rar;
    QTest::newRow("rar 5") << QByteArray("Rar!\x1A\x07\x01\x00", 8) << ArchiveFormat::Rar;
    QTest::newRow("7z") << QByteArray("7z\xBC\xAF\x27\x1C\x00\x04", 8) << ArchiveFormat::SevenZip;
    QTest::newRow("tar") << TarHeader() << ArchiveFormat::Tar;
    QTest::newRow("jpeg") << QByteArray("\xFF\xD8\xFF\xE0") << ArchiveFormat::Unknown;
    QTest::newRow("short") << QByteArray("PK") << ArchiveFormat::Unknown;
    QTest::newRow("empty") << QByteArray() << ArchiveFormat::Unknown;
}

void TestArchiveFactory::sniff_headers()
{
    QFETCH(QByteArray, header);
    QFETCH(ArchiveFormat, expected);
    QCOMPARE(SniffArchiveFormat(header), expected);
}

void TestArchiveFactory::archiveFormatName_formats_areTheirNames()
{
    QCOMPARE(ArchiveFormatName(ArchiveFormat::Zip), QStringLiteral("ZIP"));
    QCOMPARE(ArchiveFormatName(ArchiveFormat::Rar), QStringLiteral("RAR"));
    QCOMPARE(ArchiveFormatName(ArchiveFormat::SevenZip), QStringLiteral("7z"));
    QCOMPARE(ArchiveFormatName(ArchiveFormat::Tar), QStringLiteral("TAR"));
    QVERIFY(ArchiveFormatName(ArchiveFormat::Unknown).isEmpty());
}

void TestArchiveFactory::open_zip_givesAZipReader()
{
    QTemporaryDir folder;
    const QString path = WriteFile(folder, QStringLiteral("第01卷.zip"),
                                   WriteZip({ZipEntry{.name = "001.jpg", .data = "page"}}));
    VfsError error;
    const std::unique_ptr<ArchiveReader> reader = ArchiveFactory::Open(path, {}, &error);
    QVERIFY2(reader, qPrintable(error.ToLogString()));
    QCOMPARE(reader->GetFormat(), QStringLiteral("ZIP"));
    QCOMPARE(reader->GetEntries().size(), 1);
    QCOMPARE(reader->Read(0, 100).bytes, QByteArray("page"));
}

void TestArchiveFactory::open_zipNamedCbr_isStillZip()
{
    // The header decides, not the extension.
    QTemporaryDir folder;
    const QString path = WriteFile(folder, QStringLiteral("a.cbr"),
                                   WriteZip({ZipEntry{.name = "001.jpg", .data = "page"}}));
    VfsError error;
    const std::unique_ptr<ArchiveReader> reader = ArchiveFactory::Open(path, {}, &error);
    QVERIFY(reader);
    QCOMPARE(reader->GetFormat(), QStringLiteral("ZIP"));
}

void TestArchiveFactory::open_otherFormat_isUnsupportedWithItsName_data()
{
    QTest::addColumn<QByteArray>("bytes");
    QTest::addColumn<QString>("format");
    QTest::newRow("rar") << QByteArray("Rar!\x1A\x07\x01\x00 and more", 17)
                         << QStringLiteral("RAR");
    QTest::newRow("7z") << QByteArray("7z\xBC\xAF\x27\x1C and more") << QStringLiteral("7z");
    QTest::newRow("tar") << TarHeader() << QStringLiteral("TAR");
}

void TestArchiveFactory::open_otherFormat_isUnsupportedWithItsName()
{
    QFETCH(QByteArray, bytes);
    QFETCH(QString, format);
    QTemporaryDir folder;
    const QString path = WriteFile(folder, QStringLiteral("a.cbz"), bytes);
    VfsError error;
    QVERIFY(!ArchiveFactory::Open(path, {}, &error));
    QCOMPARE(error.kind, VfsError::Kind::Unsupported);
    QCOMPARE(error.detail, format);
    QCOMPARE(error.path, (VfsPath{path, QString()}));
}

void TestArchiveFactory::open_textFile_isCorrupt()
{
    QTemporaryDir folder;
    const QString path = WriteFile(folder, QStringLiteral("a.zip"),
                                   QByteArray("not an archive at all\n").repeated(50));
    VfsError error;
    QVERIFY(!ArchiveFactory::Open(path, {}, &error));
    QCOMPARE(error.kind, VfsError::Kind::Corrupt);
}

void TestArchiveFactory::open_missing_isNotFound()
{
    QTemporaryDir folder;
    VfsError error;
    QVERIFY(!ArchiveFactory::Open(folder.filePath(QStringLiteral("missing.zip")), {}, &error));
    QCOMPARE(error.kind, VfsError::Kind::NotFound);
}

void TestArchiveFactory::open_folder_isNotAFile()
{
    QTemporaryDir folder;
    QVERIFY(QDir(folder.path()).mkdir(QStringLiteral("folder.zip")));
    VfsError error;
    QVERIFY(!ArchiveFactory::Open(folder.filePath(QStringLiteral("folder.zip")), {}, &error));
    QCOMPARE(error.kind, VfsError::Kind::NotAFile);
}

}  // namespace tsuzuku

QTEST_GUILESS_MAIN(tsuzuku::TestArchiveFactory)
#include "test_ArchiveFactory.moc"
