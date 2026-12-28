#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QTest>
#include <QTimeZone>

#include "ZipWriter.h"
#include "archive/ZipReader.h"

namespace tsuzuku {

using Encoding = FilenameDecoder::Encoding;
using test::WriteZip;
using test::ZipEntry;

namespace {

const QString kPath = QStringLiteral("D:/漫畫/第01卷.zip");

// "表紙.jpg" and "表/" in Shift-JIS: 0x5C is the trail byte of 表.
const QByteArray kShiftJisCover("\x95\x5C\x8E\x86\x2E\x6A\x70\x67");
const QByteArray kShiftJisFolder("\x95\x5C/");
// "海賊王 第01卷.jpg" in Big5.
const QByteArray kBig5Name("\xAE\xFC\xB8\xE9\xA4\xFD\x20\xB2\xC4\x30\x31\xA8\xF7\x2E\x6A\x70\x67");

std::unique_ptr<ZipReader> OpenBytes(const QByteArray& bytes, VfsError* error,
                                     const ArchiveOptions& options = {})
{
    return ZipReader::Open(bytes, kPath, options, error);
}

QStringList NamesOf(const ZipReader& reader)
{
    QStringList names;
    for (const ArchiveEntry& entry : reader.GetEntries()) {
        names << entry.name;
    }
    return names;
}

void Append32(QByteArray& out, quint32 value)
{
    for (int shift = 0; shift < 32; shift += 8) {
        out += static_cast<char>((value >> shift) & 0xFF);
    }
}

// ZIP's LZMA data (method 14) whose header asks for a 512 MiB window:
// version, the size of the properties, the properties (lc, lp, pb and the
// window size), then data that never gets decoded.
QByteArray LzmaAskingFor512MiB()
{
    QByteArray data("\x09\x04\x05\x00\x5D", 5);
    Append32(data, 512U << 20);
    data += QByteArray("garbage").repeated(10);
    return data;
}

// An XZ stream (method 95) whose first block asks for a 512 MiB LZMA2 window.
QByteArray XzAskingFor512MiB()
{
    QByteArray data("\xFD\x37\x7A\x58\x5A\x00", 6);  // magic
    const QByteArray flags("\x00\x01", 2);           // check: CRC32
    data += flags;
    Append32(data, test::Crc32(flags));
    // The block header: 12 bytes, one filter, LZMA2 (0x21) with one byte of
    // properties, 34: a window of 2^(34 / 2 + 12) bytes.
    QByteArray header("\x02\x00\x21\x01\x22\x00\x00\x00", 8);
    Append32(header, test::Crc32(header));
    data += header;
    data += QByteArray("garbage").repeated(10);
    return data;
}

// An XZ stream (method 95) of "page" whose block asks for a 256 MiB LZMA2
// window, as 7-Zip's largest preset (Ultra) does: made by Python's lzma with
// a 1 MiB window, then the window's byte set to 32 (2^(32 / 2 + 12) bytes)
// and the block header's CRC32 recomputed.
QByteArray XzOfPageAskingFor256MiB()
{
    return QByteArray::fromHex(
        "fd377a585a0000016922de3602002101200000000988a576010003706167650020b60a14000118046be9f0a5"
        "9042990d010000000001595a");
}

// The content of each entry of tests/archives/methods.zip (written by
// Python's zipfile, see the README there): text, then bytes of no pattern.
QByteArray MethodsPage()
{
    QByteArray page("\xFF\xD8\xFF\xE0", 4);
    page += QByteArray("page of a comic ").repeated(512);
    quint32 x = 20261127;
    for (int i = 0; i < 8192; ++i) {
        x = (x * 1103515245U + 12345U) & 0x7FFFFFFFU;
        page += static_cast<char>((x >> 16) & 0xFF);
    }
    return page;
}

}  // namespace

// Reading ZIP archives with libzip (docs/milestones/M9-zip-cbz.md, 工作項目 2),
// with archives made by tests/archive/ZipWriter.h.
class TestZipReader : public QObject {
    Q_OBJECT

private slots:
    void open_storedAndDeflated_listsAndReadsTheEntries();
    void open_folderEntries_areFolders();
    void open_shiftJisNames_areDetected();
    void open_big5Names_areDetected();
    void open_detectionOff_usesTheFallback();
    void open_nameEndingInAnUndecodablePairWith5C_isAFile();
    void open_utf8Names_areTakenAsTheyAre();
    void open_unicodePathField_givesTheName();
    void open_undecodableName_isIncompleteAndKeepsTheBytes();
    void open_trailByte0x5c_isNotAFolder();
    void open_emptyArchive_hasNoEntries();
    void open_notAZip_isCorrupt();
    void open_truncated_isCorrupt();
    void open_severalDisks_isCorrupt();
    void open_utf8FlagOnInvalidName_isCorrupt();
    void read_encrypted_isEncrypted();
    void read_aesEncrypted_isEncrypted();
    void read_compressionMethods_giveTheData_data();
    void read_compressionMethods_giveTheData();
    void read_unsupportedMethod_namesTheMethod();
    void read_wrongCrc_isDataCorrupt();
    void read_localHeaderDamaged_isDataCorrupt();
    void read_declaredSizeOverTheLimit_isTooLarge();
    void read_longerThanDeclared_isDataCorrupt();
    void read_xzWindowAtTheLimit_isRead();
    void read_xzWindowOverTheLimit_isTooLarge();
    void read_lzmaWindowOverTheLimit_isDataCorrupt();
    void kindOfOpenError_outOfMemory_isOutOfMemory();
    void kindOfMemoryError_method_limitOrNoMemory_data();
    void kindOfMemoryError_method_limitOrNoMemory();
    void hasLegacyNames_names_whetherAnyIsNotUtf8_data();
    void hasLegacyNames_names_whetherAnyIsNotUtf8();
    void read_folder_isNotAFile();
    void readHead_storedAndDeflated_givesTheStart();
    void readHead_shortEntry_givesItAll();
    void readHead_entryThatCannotBeRead_givesTheReason();
    void open_file_readsFromDisk();
    void open_missingFile_isNotFound();
    void open_folder_isNotAFile();
    void open_whileOpen_canBeRenamedAndDeleted();
};

void TestZipReader::open_storedAndDeflated_listsAndReadsTheEntries()
{
    const QByteArray page = QByteArray("page ").repeated(500);
    const QDateTime modified(QDate(2023, 4, 5), QTime(6, 7, 8));
    const QByteArray bytes = WriteZip({
        ZipEntry{.name = "001.jpg", .data = page, .modified = modified},
        ZipEntry{.name = "002.jpg", .data = page + "2", .method = 8},
    });
    VfsError error;
    const std::unique_ptr<ZipReader> reader = OpenBytes(bytes, &error);
    QVERIFY2(reader, qPrintable(error.ToLogString()));
    QCOMPARE(reader->GetFormat(), QStringLiteral("ZIP"));
    QCOMPARE(NamesOf(*reader), QStringList({"001.jpg", "002.jpg"}));

    const ArchiveEntry& first = reader->GetEntries()[0];
    QCOMPARE(first.size, qint64(page.size()));
    QCOMPARE(first.method, quint16(0));
    QVERIFY(!first.folder);
    QVERIFY(!first.encrypted);
    QVERIFY(first.name_complete);
    QCOMPARE(first.name_encoding, Encoding::Utf8);
    // The MS-DOS time is local time; the entry has it in UTC.
    QCOMPARE(first.modified, modified.toUTC());
    QCOMPARE(first.modified.timeSpec(), Qt::UTC);
    QCOMPARE(reader->GetEntries()[1].method, quint16(8));

    const VfsData data = reader->Read(1, 1 << 20);
    QVERIFY(!data.error);
    QCOMPARE(data.bytes, page + "2");
    QCOMPARE(reader->Read(0, 1 << 20).bytes, page);
}

void TestZipReader::open_folderEntries_areFolders()
{
    const QByteArray bytes = WriteZip({
        ZipEntry{.name = "第1話/"},
        ZipEntry{.name = "第1話/001.jpg", .data = "x"},
        ZipEntry{.name = "old\\"},  // some Windows tools write backslashes
    });
    VfsError error;
    const std::unique_ptr<ZipReader> reader = OpenBytes(bytes, &error);
    QVERIFY(reader);
    QVERIFY(reader->GetEntries()[0].folder);
    QVERIFY(!reader->GetEntries()[1].folder);
    QVERIFY(reader->GetEntries()[2].folder);
}

void TestZipReader::open_shiftJisNames_areDetected()
{
    const QByteArray bytes = WriteZip({
        ZipEntry{.name = kShiftJisFolder},
        ZipEntry{.name = kShiftJisFolder + kShiftJisCover, .data = "x"},
        ZipEntry{.name = "001.jpg", .data = "x"},
    });
    VfsError error;
    // Preferring Big5 does not matter: the names are clearly Shift-JIS.
    const std::unique_ptr<ZipReader> reader =
        OpenBytes(bytes, &error, ArchiveOptions{.fallback_name_encoding = Encoding::Big5});
    QVERIFY(reader);
    QCOMPARE(reader->GetNameEncoding(), Encoding::ShiftJis);
    QCOMPARE(NamesOf(*reader), QStringList({"表/", "表/表紙.jpg", "001.jpg"}));
    QCOMPARE(reader->GetEntries()[1].name_encoding, Encoding::ShiftJis);
    QCOMPARE(reader->GetEntries()[1].raw_name, kShiftJisFolder + kShiftJisCover);
    QCOMPARE(reader->GetEntries()[2].name_encoding, Encoding::Utf8);  // ASCII
}

void TestZipReader::open_big5Names_areDetected()
{
    const QByteArray bytes = WriteZip({ZipEntry{.name = kBig5Name, .data = "x"}});
    VfsError error;
    const std::unique_ptr<ZipReader> reader = OpenBytes(bytes, &error);  // preferring Shift-JIS
    QVERIFY(reader);
    QCOMPARE(reader->GetNameEncoding(), Encoding::Big5);
    QCOMPARE(NamesOf(*reader), QStringList({"海賊王 第01卷.jpg"}));
}

void TestZipReader::open_detectionOff_usesTheFallback()
{
    const QByteArray bytes = WriteZip({ZipEntry{.name = kBig5Name, .data = "x"}});
    VfsError error;
    const std::unique_ptr<ZipReader> reader =
        OpenBytes(bytes, &error,
                  ArchiveOptions{.detect_name_encoding = false,
                                 .fallback_name_encoding = Encoding::ShiftJis});
    QVERIFY(reader);
    QCOMPARE(reader->GetNameEncoding(), Encoding::ShiftJis);
    QVERIFY(reader->GetEntries()[0].name != QStringLiteral("海賊王 第01卷.jpg"));
    QCOMPARE(reader->GetEntries()[0].name_encoding, Encoding::ShiftJis);
}

void TestZipReader::open_utf8Names_areTakenAsTheyAre()
{
    const QByteArray flagged = QStringLiteral("表紙.jpg").toUtf8();
    const QByteArray unflagged = QStringLiteral("第1話.jpg").toUtf8();
    const QByteArray bytes = WriteZip({
        ZipEntry{.name = flagged, .data = "x", .utf8 = true},
        ZipEntry{.name = unflagged, .data = "x"},  // valid UTF-8 without the flag
    });
    VfsError error;
    const std::unique_ptr<ZipReader> reader = OpenBytes(bytes, &error);
    QVERIFY(reader);
    QCOMPARE(NamesOf(*reader), QStringList({"表紙.jpg", "第1話.jpg"}));
    QCOMPARE(reader->GetEntries()[1].name_encoding, Encoding::Utf8);
}

void TestZipReader::open_unicodePathField_givesTheName()
{
    // Big5 bytes with the name in UTF-8 beside them: the UTF-8 one counts.
    const QByteArray bytes = WriteZip({ZipEntry{
        .name = kBig5Name, .data = "x", .unicode_path = QStringLiteral("ワンピース.jpg")}});
    VfsError error;
    const std::unique_ptr<ZipReader> reader = OpenBytes(bytes, &error);
    QVERIFY(reader);
    QCOMPARE(NamesOf(*reader), QStringList({"ワンピース.jpg"}));
    QCOMPARE(reader->GetEntries()[0].name_encoding, Encoding::Utf8);
}

void TestZipReader::open_undecodableName_isIncompleteAndKeepsTheBytes()
{
    // Shift-JIS by the first name; 0x81 followed by a space is not.
    const QByteArray broken("\x81 bad.jpg");
    const QByteArray bytes = WriteZip({
        ZipEntry{.name = kShiftJisCover, .data = "x"},
        ZipEntry{.name = broken, .data = "y"},
    });
    VfsError error;
    const std::unique_ptr<ZipReader> reader = OpenBytes(bytes, &error);
    QVERIFY(reader);
    const ArchiveEntry& entry = reader->GetEntries()[1];
    QVERIFY(!entry.name_complete);
    QCOMPARE(entry.name, QString(QChar::ReplacementCharacter) + QStringLiteral(" bad.jpg"));
    QCOMPARE(entry.raw_name, broken);
    QCOMPARE(entry.name_encoding, Encoding::ShiftJis);
    // The name does not keep the entry from being read.
    QCOMPARE(reader->Read(1, 100).bytes, QByteArray("y"));
}

void TestZipReader::open_trailByte0x5c_isNotAFolder()
{
    // 表 ends with 0x5C, a backslash in ASCII: decoded first, it is no folder.
    const QByteArray bytes = WriteZip({
        ZipEntry{.name = QByteArray("\x95\x5C"), .data = "x"},
        ZipEntry{.name = kShiftJisCover, .data = "x"},
    });
    VfsError error;
    const std::unique_ptr<ZipReader> reader = OpenBytes(bytes, &error);
    QVERIFY(reader);
    QCOMPARE(reader->GetEntries()[0].name, QStringLiteral("表"));
    QVERIFY(!reader->GetEntries()[0].folder);
}

void TestZipReader::open_emptyArchive_hasNoEntries()
{
    VfsError error;
    const std::unique_ptr<ZipReader> reader = OpenBytes(WriteZip({}), &error);
    QVERIFY(reader);
    QVERIFY(reader->GetEntries().isEmpty());
}

void TestZipReader::open_notAZip_isCorrupt()
{
    VfsError error;
    QVERIFY(!OpenBytes(QByteArray("this is not an archive").repeated(10), &error));
    QCOMPARE(error.kind, VfsError::Kind::Corrupt);
    QCOMPARE(error.path, (VfsPath{kPath, QString()}));
    QVERIFY(!error.detail.isEmpty());  // libzip's message
}

void TestZipReader::open_truncated_isCorrupt()
{
    const QByteArray bytes = WriteZip({ZipEntry{.name = "001.jpg", .data = "x"}});
    VfsError error;
    QVERIFY(!OpenBytes(bytes.left(bytes.size() - 10), &error));
    QCOMPARE(error.kind, VfsError::Kind::Corrupt);
}

void TestZipReader::open_severalDisks_isCorrupt()
{
    // A part of an archive split over several disks: the end of central
    // directory counts fewer entries on this disk than in all (libzip 1.12's
    // sign of one, ZIP_ER_MULTIDISK). Not read, as libzip does not.
    QByteArray bytes = WriteZip({ZipEntry{.name = "001.jpg", .data = "x"}});
    const qsizetype end = bytes.lastIndexOf(QByteArray("PK\x05\x06", 4));
    QVERIFY(end > 0);
    bytes[end + 8] = 0;  // the entries on this disk, of 1
    VfsError error;
    QVERIFY(!OpenBytes(bytes, &error));
    QCOMPARE(error.kind, VfsError::Kind::Corrupt);
}

void TestZipReader::open_utf8FlagOnInvalidName_isCorrupt()
{
    // libzip refuses the whole archive (docs/milestones/M9-zip-cbz.md, 實作時的決定).
    const QByteArray bytes =
        WriteZip({ZipEntry{.name = kShiftJisCover, .data = "x", .utf8 = true}});
    VfsError error;
    QVERIFY(!OpenBytes(bytes, &error));
    QCOMPARE(error.kind, VfsError::Kind::Corrupt);
}

void TestZipReader::read_encrypted_isEncrypted()
{
    const QByteArray bytes =
        WriteZip({ZipEntry{.name = "001.jpg", .data = "x", .encrypted = true}});
    VfsError error;
    const std::unique_ptr<ZipReader> reader = OpenBytes(bytes, &error);
    QVERIFY(reader);
    QVERIFY(reader->GetEntries()[0].encrypted);
    const VfsData data = reader->Read(0, 100);
    QVERIFY(data.error);
    QCOMPARE(data.error->kind, VfsError::Kind::Encrypted);
    // The format first, as LibarchiveReader's "RAR": the message names it
    // (docs/milestones/M17-rar-7z.md, 加密的 ZIP、RAR、7z).
    QCOMPARE(data.error->detail, QStringLiteral("ZIP (ZipCrypto)"));
    QCOMPARE(data.error->path, (VfsPath{kPath, QStringLiteral("001.jpg")}));
}

void TestZipReader::read_aesEncrypted_isEncrypted()
{
    // libzip is built without AES (M18.4): an entry is never decrypted, as
    // passwords are not asked for (M17). One of WinZip's AES is still told
    // encrypted, the method from its extra field.
    const QByteArray bytes = WriteZip(
        {ZipEntry{.name = "001.jpg", .data = "x", .method = 8, .encrypted = true, .aes = 3}});
    VfsError error;
    const std::unique_ptr<ZipReader> reader = OpenBytes(bytes, &error);
    QVERIFY2(reader, qPrintable(error.ToLogString()));
    QVERIFY(reader->GetEntries()[0].encrypted);
    const VfsData data = reader->Read(0, 100);
    QVERIFY(data.error);
    QCOMPARE(data.error->kind, VfsError::Kind::Encrypted);
    QCOMPARE(data.error->detail, QStringLiteral("ZIP (AES-256)"));
}

void TestZipReader::read_compressionMethods_giveTheData_data()
{
    QTest::addColumn<QString>("name");
    for (const char* name : {"stored.bin", "deflated.bin", "bzip2.bin", "lzma.bin", "zstd.bin"}) {
        QTest::newRow(name) << QString::fromLatin1(name);
    }
}

void TestZipReader::read_compressionMethods_giveTheData()
{
    // Each method libzip is built with gives the content back (M18.4: zlib,
    // zstd and the others it decompresses with are updated). XZ, which
    // Python's zipfile cannot write: read_xzWindowAtTheLimit_isRead.
    QFETCH(QString, name);
    VfsError error;
    const std::unique_ptr<ZipReader> reader = ZipReader::Open(
        QStringLiteral(TSUZUKU_SOURCE_DIR "/tests/archives/methods.zip"), {}, &error);
    QVERIFY2(reader, qPrintable(error.ToLogString()));
    const qsizetype index = NamesOf(*reader).indexOf(name);
    QVERIFY(index >= 0);
    const VfsData data = reader->Read(index, 1 << 20);
    if (data.error) {
        QFAIL(qPrintable(data.error->ToLogString()));
    }
    QCOMPARE(data.bytes, MethodsPage());
}

void TestZipReader::read_unsupportedMethod_namesTheMethod()
{
    const QByteArray bytes = WriteZip({
        ZipEntry{.name = "deflate64.jpg", .data = "x", .method = 9},
        ZipEntry{.name = "unknown.jpg", .data = "x", .method = 200},
    });
    VfsError error;
    const std::unique_ptr<ZipReader> reader = OpenBytes(bytes, &error);
    QVERIFY(reader);
    VfsData data = reader->Read(0, 100);
    QVERIFY(data.error);
    QCOMPARE(data.error->kind, VfsError::Kind::UnsupportedMethod);
    QCOMPARE(data.error->detail, QStringLiteral("Deflate64 (method 9)"));
    data = reader->Read(1, 100);
    QVERIFY(data.error);
    QCOMPARE(data.error->detail, QStringLiteral("method 200"));
}

void TestZipReader::read_wrongCrc_isDataCorrupt()
{
    const QByteArray bytes = WriteZip({
        ZipEntry{.name = "stored.jpg", .data = "data", .crc = 1},
        ZipEntry{.name = "deflated.jpg",
                 .data = QByteArray("data").repeated(100),
                 .method = 8,
                 .crc = 1},
    });
    VfsError error;
    const std::unique_ptr<ZipReader> reader = OpenBytes(bytes, &error);
    QVERIFY(reader);
    for (const qsizetype index : {0, 1}) {
        const VfsData data = reader->Read(index, 1 << 20);
        QVERIFY(data.error);
        QCOMPARE(data.error->kind, VfsError::Kind::DataCorrupt);
        QVERIFY(data.bytes.isEmpty());
    }
}

void TestZipReader::read_localHeaderDamaged_isDataCorrupt()
{
    // The central directory is whole, the entry's own header is not: found
    // when the entry is read, for that entry only (the others are read).
    QByteArray bytes = WriteZip({
        ZipEntry{.name = "001.jpg", .data = "first"},
        ZipEntry{.name = "002.jpg", .data = "second"},
    });
    QVERIFY(bytes.startsWith(QByteArray("PK\x03\x04", 4)));
    bytes[2] = 9;  // the first local header's signature
    VfsError error;
    const std::unique_ptr<ZipReader> reader = OpenBytes(bytes, &error);
    QVERIFY(reader);
    VfsData data = reader->Read(0, 1 << 20);
    QVERIFY(data.error);
    QCOMPARE(data.error->kind, VfsError::Kind::DataCorrupt);
    QCOMPARE(data.error->path, (VfsPath{kPath, QStringLiteral("001.jpg")}));
    data = reader->ReadHead(0, 100);
    QVERIFY(data.error);
    QCOMPARE(data.error->kind, VfsError::Kind::DataCorrupt);
    data = reader->Read(1, 1 << 20);
    QVERIFY(!data.error);
    QCOMPARE(data.bytes, QByteArray("second"));
}

void TestZipReader::read_declaredSizeOverTheLimit_isTooLarge()
{
    // The declared size counts before anything is read or allocated.
    const QByteArray bytes =
        WriteZip({ZipEntry{.name = "bomb.jpg", .data = "x", .method = 8, .size = 0xFFFFFF00U}});
    VfsError error;
    const std::unique_ptr<ZipReader> reader = OpenBytes(bytes, &error);
    QVERIFY(reader);
    const VfsData data = reader->Read(0, 1 << 20);
    QVERIFY(data.error);
    QCOMPARE(data.error->kind, VfsError::Kind::TooLarge);
}

void TestZipReader::read_longerThanDeclared_isDataCorrupt()
{
    // Deflated data that decompresses to more than the size declares.
    const QByteArray bytes = WriteZip({ZipEntry{
        .name = "a.jpg", .data = QByteArray("x").repeated(5000), .method = 8, .size = 10}});
    VfsError error;
    const std::unique_ptr<ZipReader> reader = OpenBytes(bytes, &error);
    QVERIFY(reader);
    const VfsData data = reader->Read(0, 1 << 20);
    QVERIFY(data.error);
    QCOMPARE(data.error->kind, VfsError::Kind::DataCorrupt);
}

void TestZipReader::read_xzWindowAtTheLimit_isRead()
{
    // The limit is on all of the decoder (vcpkg-ports/libzip): a 256 MiB
    // window and the rest of the decoder fit (docs/milestones/M17-rar-7z.md,
    // 待確認問題 9).
    const QByteArray bytes = WriteZip({ZipEntry{.name = "a.jpg",
                                                .data = XzOfPageAskingFor256MiB(),
                                                .method = 95,
                                                .crc = test::Crc32("page"),
                                                .size = 4}});
    VfsError error;
    const std::unique_ptr<ZipReader> reader = OpenBytes(bytes, &error);
    QVERIFY(reader);
    const VfsData read = reader->Read(0, 1 << 20);
    QVERIFY2(!read.error, qPrintable(read.error ? read.error->ToLogString() : QString()));
    QCOMPARE(read.bytes, QByteArray("page"));
}

void TestZipReader::read_xzWindowOverTheLimit_isTooLarge()
{
    // libzip is built with a limit for windows up to 256 MiB
    // (vcpkg-ports/libzip): an entry asking for more fails before the window
    // is allocated, instead of getting whatever its header asks for, up to
    // 4 GiB.
    const QByteArray bytes = WriteZip(
        {ZipEntry{.name = "a.jpg", .data = XzAskingFor512MiB(), .method = 95, .size = 1000}});
    VfsError error;
    const std::unique_ptr<ZipReader> reader = OpenBytes(bytes, &error);
    QVERIFY(reader);
    const VfsData read = reader->Read(0, 1 << 20);
    QVERIFY(read.error);
    QCOMPARE(read.error->kind, VfsError::Kind::TooLarge);
}

void TestZipReader::read_lzmaWindowOverTheLimit_isDataCorrupt()
{
    // The same limit for LZMA, which libzip reports as invalid compressed
    // data: any error while it reads the LZMA header is. That the window is
    // not allocated is checked by fuzz_zip, which starts from such an
    // archive (tests/archives/lzma-3gb-window.zip).
    const QByteArray bytes = WriteZip(
        {ZipEntry{.name = "a.jpg", .data = LzmaAskingFor512MiB(), .method = 14, .size = 1000}});
    VfsError error;
    const std::unique_ptr<ZipReader> reader = OpenBytes(bytes, &error);
    QVERIFY(reader);
    const VfsData read = reader->Read(0, 1 << 20);
    QVERIFY(read.error);
    QCOMPARE(read.error->kind, VfsError::Kind::DataCorrupt);
}

void TestZipReader::kindOfOpenError_outOfMemory_isOutOfMemory()
{
    // Memory running out while opening (14: ZIP_ER_MEMORY) is not another
    // error, kept for a cover (M31.5, ARC 的觀察 a): an image's memory
    // running out is not.
    QCOMPARE(ZipReader::KindOfOpenError(14, 0), VfsError::Kind::OutOfMemory);
    QCOMPARE(ZipReader::KindOfOpenError(19, 0), VfsError::Kind::Corrupt);  // ZIP_ER_NOZIP
}

void TestZipReader::kindOfMemoryError_method_limitOrNoMemory_data()
{
    // docs/milestones/M18.5-memory.md, 工作項目 6: libzip says ZIP_ER_MEMORY
    // both when memory cannot be allocated and when an XZ entry's window is
    // over the limit (read_xzWindowOverTheLimit_isTooLarge). LZMA's over the
    // limit is invalid data to it (read_lzmaWindowOverTheLimit_isDataCorrupt).
    QTest::addColumn<int>("method");
    QTest::addColumn<VfsError::Kind>("kind");
    QTest::newRow("stored") << 0 << VfsError::Kind::OutOfMemory;
    QTest::newRow("deflate") << 8 << VfsError::Kind::OutOfMemory;
    QTest::newRow("bzip2") << 12 << VfsError::Kind::OutOfMemory;
    QTest::newRow("LZMA") << 14 << VfsError::Kind::OutOfMemory;
    QTest::newRow("Zstandard") << 93 << VfsError::Kind::OutOfMemory;
    QTest::newRow("XZ") << 95 << VfsError::Kind::TooLarge;
}

void TestZipReader::kindOfMemoryError_method_limitOrNoMemory()
{
    QFETCH(int, method);
    QFETCH(VfsError::Kind, kind);
    QCOMPARE(ZipReader::KindOfMemoryError(quint16(method)), kind);
}

void TestZipReader::hasLegacyNames_names_whetherAnyIsNotUtf8_data()
{
    // Whatever they were decoded with (docs/milestones/M17-rar-7z.md, 以其他
    // 編碼重新開啟): forcing UTF-8 on them keeps them names to choose for.
    QTest::addColumn<QList<ZipEntry>>("entries");
    QTest::addColumn<ArchiveOptions>("options");
    QTest::addColumn<bool>("legacy");
    const ArchiveOptions utf8{.detect_name_encoding = false,
                              .fallback_name_encoding = FilenameDecoder::Encoding::Utf8};
    QTest::newRow("shift-jis") << QList<ZipEntry>{ZipEntry{.name = kShiftJisCover, .data = "x"}}
                               << ArchiveOptions{} << true;
    QTest::newRow("shift-jis read as utf-8")
        << QList<ZipEntry>{ZipEntry{.name = kShiftJisCover, .data = "x"}} << utf8 << true;
    QTest::newRow("one of two") << QList<ZipEntry>{ZipEntry{.name = "001.jpg", .data = "x"},
                                                   ZipEntry{.name = kBig5Name, .data = "x"}}
                                << ArchiveOptions{} << true;
    QTest::newRow("utf-8 flag") << QList<ZipEntry>{ZipEntry{
                                       .name = "表紙.jpg", .data = "x", .utf8 = true}}
                                << ArchiveOptions{} << false;
    QTest::newRow("utf-8 without the flag")
        << QList<ZipEntry>{ZipEntry{.name = "表紙.jpg", .data = "x"}} << ArchiveOptions{} << false;
    QTest::newRow("ascii") << QList<ZipEntry>{ZipEntry{.name = "001.jpg", .data = "x"}}
                           << ArchiveOptions{} << false;
}

void TestZipReader::hasLegacyNames_names_whetherAnyIsNotUtf8()
{
    QFETCH(QList<ZipEntry>, entries);
    QFETCH(ArchiveOptions, options);
    QFETCH(bool, legacy);
    VfsError error;
    const std::unique_ptr<ZipReader> reader = OpenBytes(WriteZip(entries), &error, options);
    QVERIFY2(reader, qPrintable(error.ToLogString()));
    QCOMPARE(reader->HasLegacyNames(), legacy);
}

void TestZipReader::read_folder_isNotAFile()
{
    VfsError error;
    const std::unique_ptr<ZipReader> reader = OpenBytes(WriteZip({ZipEntry{.name = "a/"}}), &error);
    QVERIFY(reader);
    const VfsData data = reader->Read(0, 100);
    QVERIFY(data.error);
    QCOMPARE(data.error->kind, VfsError::Kind::NotAFile);
    QVERIFY(reader->Read(5, 100).error);  // no such entry
}

void TestZipReader::readHead_storedAndDeflated_givesTheStart()
{
    // Only the start is decompressed: the CRC, which libzip checks at the end
    // of the entry, is not, and the load of the whole page reports it.
    QByteArray content;
    for (int i = 0; i < 5000; ++i) {
        content.append(static_cast<char>('a' + i % 26));
    }
    const QByteArray bytes = WriteZip({
        ZipEntry{.name = "stored.jpg", .data = content},
        ZipEntry{.name = "deflated.jpg", .data = content, .method = 8},
        ZipEntry{.name = "wrong-crc.jpg", .data = content, .method = 8, .crc = 1},
    });
    VfsError error;
    const std::unique_ptr<ZipReader> reader = OpenBytes(bytes, &error);
    QVERIFY(reader);
    for (const qsizetype index : {0, 1, 2}) {
        const VfsData data = reader->ReadHead(index, 100);
        QVERIFY2(!data.error, qPrintable(data.error ? data.error->ToLogString() : QString()));
        QCOMPARE(data.bytes, content.left(100));
    }
}

void TestZipReader::readHead_shortEntry_givesItAll()
{
    VfsError error;
    const std::unique_ptr<ZipReader> reader =
        OpenBytes(WriteZip({ZipEntry{.name = "001.jpg", .data = "page", .method = 8}}), &error);
    QVERIFY(reader);
    const VfsData data = reader->ReadHead(0, 65536);
    QVERIFY(!data.error);
    QCOMPARE(data.bytes, QByteArray("page"));
}

void TestZipReader::readHead_entryThatCannotBeRead_givesTheReason()
{
    VfsError error;
    const std::unique_ptr<ZipReader> reader =
        OpenBytes(WriteZip({
                      ZipEntry{.name = "encrypted.jpg", .data = "x", .encrypted = true},
                      ZipEntry{.name = "unknown.jpg", .data = "x", .method = 200},
                      ZipEntry{.name = "a/"},
                  }),
                  &error);
    QVERIFY(reader);
    VfsData data = reader->ReadHead(0, 100);
    QVERIFY(data.error);
    QCOMPARE(data.error->kind, VfsError::Kind::Encrypted);
    QCOMPARE(data.error->path, (VfsPath{kPath, QStringLiteral("encrypted.jpg")}));
    data = reader->ReadHead(1, 100);
    QVERIFY(data.error);
    QCOMPARE(data.error->kind, VfsError::Kind::UnsupportedMethod);
    data = reader->ReadHead(2, 100);
    QVERIFY(data.error);
    QCOMPARE(data.error->kind, VfsError::Kind::NotAFile);
    QVERIFY(reader->ReadHead(5, 100).error);  // no such entry
}

void TestZipReader::open_file_readsFromDisk()
{
    QTemporaryDir folder;
    QVERIFY(folder.isValid());
    const QString path = folder.filePath(QStringLiteral("第01卷.cbz"));
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write(WriteZip({ZipEntry{.name = "001.jpg", .data = "page", .method = 8}}));
    file.close();

    VfsError error;
    const std::unique_ptr<ZipReader> reader = ZipReader::Open(path, {}, &error);
    QVERIFY2(reader, qPrintable(error.ToLogString()));
    QCOMPARE(NamesOf(*reader), QStringList({"001.jpg"}));
    QCOMPARE(reader->Read(0, 100).bytes, QByteArray("page"));
}

void TestZipReader::open_missingFile_isNotFound()
{
    QTemporaryDir folder;
    VfsError error;
    QVERIFY(!ZipReader::Open(folder.filePath(QStringLiteral("missing.zip")), {}, &error));
    QCOMPARE(error.kind, VfsError::Kind::NotFound);
}

void TestZipReader::open_folder_isNotAFile()
{
    QTemporaryDir folder;
    QVERIFY(QDir(folder.path()).mkdir(QStringLiteral("folder.zip")));
    VfsError error;
    QVERIFY(!ZipReader::Open(folder.filePath(QStringLiteral("folder.zip")), {}, &error));
    QCOMPARE(error.kind, VfsError::Kind::NotAFile);
}

void TestZipReader::open_whileOpen_canBeRenamedAndDeleted()
{
    QTemporaryDir folder;
    const QString path = folder.filePath(QStringLiteral("a.zip"));
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write(WriteZip({ZipEntry{.name = "001.jpg", .data = "page"}}));
    file.close();

    VfsError error;
    const std::unique_ptr<ZipReader> reader = ZipReader::Open(path, {}, &error);
    QVERIFY(reader);
    // As the file manager or Tsuzuku's own file operations would.
    const QString renamed = folder.filePath(QStringLiteral("b.zip"));
    QVERIFY(QFile::rename(path, renamed));
    QCOMPARE(reader->Read(0, 100).bytes, QByteArray("page"));
    QVERIFY(QFile::remove(renamed));
}

void TestZipReader::open_nameEndingInAnUndecodablePairWith5C_isAFile()
{
    // Its last byte 0x5C, the second byte of a character that cannot be
    // decoded (docs/milestones/M31-bug-fixes.md): no backslash, not a folder.
    const QByteArray bytes = WriteZip({ZipEntry{.name = QByteArray("cover\x9E\x5C"), .data = "x"}});
    VfsError error;
    const std::unique_ptr<ZipReader> reader = OpenBytes(
        bytes, &error,
        ArchiveOptions{.detect_name_encoding = false, .fallback_name_encoding = Encoding::Big5});
    QVERIFY(reader);
    QCOMPARE(reader->GetEntries().size(), qsizetype(1));
    QVERIFY(!reader->GetEntries()[0].folder);
    QCOMPARE(reader->GetEntries()[0].name,
             QStringLiteral("cover") + QString(2, QChar::ReplacementCharacter));
}

}  // namespace tsuzuku

QTEST_GUILESS_MAIN(tsuzuku::TestZipReader)
#include "test_ZipReader.moc"
