#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QTest>

#include <algorithm>

#include "LibarchiveWriter.h"
#include "ZipWriter.h"
#include "archive/ArchiveFactory.h"

namespace tsuzuku {

using test::LibarchiveEntry;
using test::LibarchiveFormat;
using test::WriteLibarchive;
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

// A file of tests/archives (README.md there).
QString Data(const QString& name)
{
    return QStringLiteral(TSUZUKU_SOURCE_DIR "/tests/archives/") + name;
}

QByteArray ReadData(const QString& name)
{
    QFile file(Data(name));
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

// One page, 001.jpg, in an archive libarchive writes.
QByteArray OnePage(LibarchiveFormat format)
{
    return WriteLibarchive(
        format, {LibarchiveEntry{.name = QStringLiteral("001.jpg"), .data = QByteArray("page")}});
}

}  // namespace

// Choosing the reader by the archive's first bytes
// (docs/milestones/M9-zip-cbz.md, 工作項目 2; RAR, 7z and TAR:
// docs/milestones/M17-rar-7z.md).
class TestArchiveFactory : public QObject {
    Q_OBJECT

private slots:
    void sniff_headers_data();
    void sniff_headers();
    void sniffRarHeader_headers_giveVersionAndFlags_data();
    void sniffRarHeader_headers_giveVersionAndFlags();
    void archiveFormatName_formats_areTheirNames();
    void open_zip_givesAZipReader();
    void open_zipNamedCbr_isStillZip();
    void open_libarchiveFormat_givesItsReader_data();
    void open_libarchiveFormat_givesItsReader();
    void open_damagedLibarchiveFormat_isCorrupt_data();
    void open_damagedLibarchiveFormat_isCorrupt();
    void open_solidRar4_isUnsupported();
    void open_solidRar4WithEncryptedNames_isEncrypted();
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
    // A compressed TAR is one stream: libarchive takes it apart.
    QTest::newRow("tar.gz") << OnePage(LibarchiveFormat::TarGzip) << ArchiveFormat::Tar;
    QTest::newRow("bzip2") << QByteArray("BZh91AY&SY") << ArchiveFormat::Tar;
    QTest::newRow("xz") << QByteArray(
                               "\xFD"
                               "7zXZ\x00\x00\x04",
                               8)
                        << ArchiveFormat::Tar;
    QTest::newRow("zstd") << QByteArray("\x28\xB5\x2F\xFD\x24\x00", 6) << ArchiveFormat::Tar;
    // lzma (LZMA_Alone) has no magic number: its properties and dictionary
    // size as libarchive tells it (M17's review: it was taken for a ZIP).
    QTest::newRow("tar.lzma") << OnePage(LibarchiveFormat::TarLzma) << ArchiveFormat::Tar;
    QTest::newRow("lzma, odd dictionary")
        << QByteArray("\x5D\x01\x02\x03\x04\xFF\xFF\xFF\xFF\xFF\xFF\xFF\xFF", 13)
        << ArchiveFormat::Unknown;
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

void TestArchiveFactory::sniffRarHeader_headers_giveVersionAndFlags_data()
{
    // tests/archives/README.md: libarchive's files, and two made solid.
    QTest::addColumn<QByteArray>("header");
    QTest::addColumn<bool>("rar");
    QTest::addColumn<int>("version");
    QTest::addColumn<bool>("solid");
    QTest::addColumn<bool>("headers_encrypted");
    const auto file = [](const char* name) {
        return ReadData(QString::fromLatin1(name)).left(kArchiveHeaderSize);
    };
    QTest::newRow("rar 4") << file("libarchive/test_read_format_rar.rar") << true << 4 << false
                           << false;
    QTest::newRow("rar 4 solid") << file("rar4-solid-flag.rar") << true << 4 << true << false;
    QTest::newRow("rar 4 encrypted names")
        << file("libarchive/test_read_format_rar_encryption_header.rar") << true << 4 << false
        << true;
    QTest::newRow("rar 4 solid, encrypted names")
        << file("rar4-solid-encrypted-names.rar") << true << 4 << true << true;
    QTest::newRow("rar 5") << file("libarchive/test_read_format_rar5_multiple_files.rar") << true
                           << 5 << false << false;
    QTest::newRow("rar 5 solid") << file(
                                        "libarchive/test_read_format_rar5_multiple_files_solid.rar")
                                 << true << 5 << true << false;
    QTest::newRow("rar 5 encrypted names")
        << file("libarchive/test_read_format_rar5_encrypted_filenames.rar") << true << 5 << false
        << true;
    QTest::newRow("zip") << WriteZip({}) << false << 0 << false << false;
    QTest::newRow("rar 4 signature only")
        << QByteArray("Rar!\x1A\x07\x00", 7) << false << 0 << false << false;
    // Not the main header (0x73) after the signature.
    QTest::newRow("rar 4 other header")
        << QByteArray("Rar!\x1A\x07\x00", 7) + QByteArray::fromHex("0000740800") << false << 0
        << false << false;
    QTest::newRow("rar 5 signature only")
        << QByteArray("Rar!\x1A\x07\x01\x00", 8) << false << 0 << false << false;
}

void TestArchiveFactory::sniffRarHeader_headers_giveVersionAndFlags()
{
    QFETCH(QByteArray, header);
    QFETCH(bool, rar);
    QFETCH(int, version);
    QFETCH(bool, solid);
    QFETCH(bool, headers_encrypted);
    const std::optional<RarHeaderInfo> info = SniffRarHeader(header);
    QCOMPARE(info.has_value(), rar);
    if (info) {
        QCOMPARE(info->version, version);
        QCOMPARE(info->solid, solid);
        QCOMPARE(info->headers_encrypted, headers_encrypted);
    }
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

void TestArchiveFactory::open_libarchiveFormat_givesItsReader_data()
{
    QTest::addColumn<QByteArray>("bytes");
    QTest::addColumn<QString>("format");
    QTest::addColumn<QString>("name");  // of an entry
    QTest::addColumn<QByteArray>("content");
    QTest::newRow("rar 4") << ReadData(QStringLiteral("libarchive/test_read_format_rar.rar"))
                           << QStringLiteral("RAR") << QStringLiteral("test.txt")
                           << QByteArray("test text document\r\n");
    QTest::newRow("7z") << OnePage(LibarchiveFormat::SevenZip) << QStringLiteral("7z")
                        << QStringLiteral("001.jpg") << QByteArray("page");
    QTest::newRow("tar") << OnePage(LibarchiveFormat::Tar) << QStringLiteral("TAR")
                         << QStringLiteral("001.jpg") << QByteArray("page");
    QTest::newRow("tar.gz") << OnePage(LibarchiveFormat::TarGzip) << QStringLiteral("TAR")
                            << QStringLiteral("001.jpg") << QByteArray("page");
    QTest::newRow("tar.lzma") << OnePage(LibarchiveFormat::TarLzma) << QStringLiteral("TAR")
                              << QStringLiteral("001.jpg") << QByteArray("page");
}

void TestArchiveFactory::open_libarchiveFormat_givesItsReader()
{
    // Named .cbz: the header decides, not the extension.
    QFETCH(QByteArray, bytes);
    QFETCH(QString, format);
    QFETCH(QString, name);
    QFETCH(QByteArray, content);
    QVERIFY(!bytes.isEmpty());
    QTemporaryDir folder;
    const QString path = WriteFile(folder, QStringLiteral("a.cbz"), bytes);
    VfsError error;
    const std::unique_ptr<ArchiveReader> reader = ArchiveFactory::Open(path, {}, &error);
    QVERIFY2(reader, qPrintable(error.ToLogString()));
    QCOMPARE(reader->GetFormat(), format);
    const QList<ArchiveEntry>& entries = reader->GetEntries();
    const auto entry =
        std::find_if(entries.cbegin(), entries.cend(),
                     [&name](const ArchiveEntry& item) { return item.name == name; });
    QVERIFY(entry != entries.cend());
    QCOMPARE(reader->Read(entry - entries.cbegin(), 1000).bytes, content);
}

void TestArchiveFactory::open_damagedLibarchiveFormat_isCorrupt_data()
{
    // The signature, then nothing that can be read.
    QTest::addColumn<QByteArray>("bytes");
    QTest::newRow("rar") << QByteArray("Rar!\x1A\x07\x01\x00 and more", 17);
    QTest::newRow("7z") << QByteArray("7z\xBC\xAF\x27\x1C and more");
    QTest::newRow("tar") << TarHeader();  // no checksum
}

void TestArchiveFactory::open_damagedLibarchiveFormat_isCorrupt()
{
    QFETCH(QByteArray, bytes);
    QTemporaryDir folder;
    const QString path = WriteFile(folder, QStringLiteral("a.cbz"), bytes);
    VfsError error;
    QVERIFY(!ArchiveFactory::Open(path, {}, &error));
    QCOMPARE(error.kind, VfsError::Kind::Corrupt);
    QCOMPARE(error.path, (VfsPath{path, QString()}));
}

void TestArchiveFactory::open_solidRar4_isUnsupported()
{
    // libarchive cannot read them (docs/milestones/M17-rar-7z.md, 待確認問題 8).
    VfsError error;
    const QString path = Data(QStringLiteral("rar4-solid-flag.rar"));
    QVERIFY(!ArchiveFactory::Open(path, {}, &error));
    QCOMPARE(error.kind, VfsError::Kind::Unsupported);
    QCOMPARE(error.detail, kRar4SolidDetail);
    QCOMPARE(error.path, (VfsPath{path, QString()}));
}

void TestArchiveFactory::open_solidRar4WithEncryptedNames_isEncrypted()
{
    // Encrypted says more: it could not be read anyway.
    VfsError error;
    QVERIFY(
        !ArchiveFactory::Open(Data(QStringLiteral("rar4-solid-encrypted-names.rar")), {}, &error));
    QCOMPARE(error.kind, VfsError::Kind::Encrypted);
    QCOMPARE(error.detail, QStringLiteral("RAR"));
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
