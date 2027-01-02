#include <QFile>
#include <QFileInfo>
#include <QRandomGenerator>
#include <QScopeGuard>
#include <QTemporaryDir>
#include <QTest>
#include <QTimeZone>

#include <cerrno>
#include <chrono>
#include <memory>

#include "LibarchiveWriter.h"
#include "archive/ArchiveDataCache.h"
#include "archive/ArchiveFactory.h"
#include "archive/LibarchiveReader.h"

namespace tsuzuku {

using test::LibarchiveEntry;
using test::LibarchiveFormat;
using test::WriteLibarchive;

namespace {

// CRC-32 as 7z's headers have it (zlib's).
quint32 Crc32(QByteArrayView bytes)
{
    quint32 crc = 0xFFFFFFFF;
    for (const char byte : bytes) {
        crc ^= quint8(byte);
        for (int bit = 0; bit < 8; ++bit) {
            crc = (crc >> 1) ^ (0xEDB88320 & (0 - (crc & 1)));
        }
    }
    return ~crc;
}

QByteArray LittleEndian(quint64 value, int size)
{
    QByteArray bytes;
    for (int i = 0; i < size; ++i) {
        bytes += char(value >> (8 * i));
    }
    return bytes;
}

// A number in 7z's headers: the leading 1 bits of the first byte count the
// bytes after it, little-endian below the first byte's other bits.
QByteArray SevenZipNumber(quint64 value)
{
    for (int extra = 0; extra < 8; ++extra) {
        if ((value >> (8 * extra)) < (quint64(1) << (7 - extra))) {
            return QByteArray(1, char(((0xFF00 >> extra) & 0xFF) | (value >> (8 * extra)))) +
                   LittleEndian(value, extra);
        }
    }
    return QByteArray(1, '\xFF') + LittleEndian(value, 8);
}

// A 7z archive of packed (the packed streams) and header after them, the
// header said to be header_size bytes (its own size by default).
QByteArray SevenZip(const QByteArray& packed, const QByteArray& header, qint64 header_size = -1)
{
    const QByteArray start = LittleEndian(packed.size(), 8) +
                             LittleEndian(header_size < 0 ? header.size() : header_size, 8) +
                             LittleEndian(Crc32(header), 4);
    return QByteArray("7z\xBC\xAF\x27\x1C\x00\x04", 8) + LittleEndian(Crc32(start), 4) + start +
           packed + header;
}

// A ustar header written by hand: the name, the size it declares and the
// type; the checksum worked out.
QByteArray TarHeader(const QByteArray& name, qint64 size, char type)
{
    QByteArray header(512, '\0');  // the fields not written are zeros
    const auto put = [&header](qsizetype at, const QByteArray& text) {
        header.replace(at, text.size(), text);
    };
    put(0, name);
    put(100, "0000644");                                            // mode
    put(108, "0000000");                                            // owner
    put(116, "0000000");                                            // group
    put(124, QByteArray::number(size, 8).rightJustified(11, '0'));  // size
    put(136, "00000000000");                                        // time
    put(148, "        ");  // the checksum, as spaces to work it out
    header[156] = type;
    put(257, "ustar");
    put(263, "00");
    int sum = 0;
    for (const char c : std::as_const(header)) {
        sum += static_cast<uchar>(c);
    }
    put(148, QByteArray::number(sum, 8).rightJustified(6, '0'));
    header[154] = '\0';
    return header;
}

// A RAR 4 header: the low 16 bits of the CRC-32 of the rest, its type,
// flags and size, then the fields.
QByteArray Rar4Header(char type, quint16 flags, const QByteArray& fields)
{
    const QByteArray rest =
        QByteArray(1, type) + LittleEndian(flags, 2) + LittleEndian(7 + fields.size(), 2) + fields;
    return LittleEndian(Crc32(rest) & 0xFFFF, 2) + rest;
}

// A RAR 4 of stored files, not solid (as scripts/make-test-folders.ps1
// writes them): libarchive reads each header, then seeks to the next.
QByteArray Rar4(const QList<QPair<QByteArray, QByteArray>>& files)
{
    QByteArray rar = QByteArray("Rar!\x1A\x07\x00", 7) + Rar4Header('\x73', 0, QByteArray(6, '\0'));
    for (const auto& [name, data] : files) {
        const QByteArray fields =
            LittleEndian(data.size(), 4) + LittleEndian(data.size(), 4) +  // packed, unpacked
            QByteArray(1, '\x02') +                                        // made on Windows
            LittleEndian(Crc32(data), 4) + LittleEndian(0x5A216000, 4) +   // a date and a time
            QByteArray("\x1D\x30", 2) +  // the version to extract it (2.9), stored
            LittleEndian(name.size(), 2) + LittleEndian(0x20, 4) + name;  // attributes: archive
        rar += Rar4Header('\x74', 0x8000, fields) + data;
    }
    return rar + Rar4Header('\x7B', 0x4000, QByteArray());
}

}  // namespace

// RAR, 7z and TAR with libarchive (docs/milestones/M17-rar-7z.md). RAR files
// are libarchive's own test files (tests/archives/README.md); 7z and TAR
// are written by libarchive here.
class TestLibarchiveReader : public QObject {
    Q_OBJECT

private slots:
    void init();
    void cleanup();

    void open_rar4_listsFilesAndFoldersWithoutLinks();
    void read_rar4_givesTheContent();
    void open_rar4UnicodeNames_asStored();
    void open_rar4NameAsBytes_decodedAsUtf8();
    void open_rar4ShiftJisNames_secondBytes5cKept();
    void open_rar4NameThatCannotBeRead_listedByItsPlace();
    void open_rar5_listsAndReadsEveryEntry();
    void open_rar5UnicodeNames_asStored();
    void read_storedEntryDamaged_isCorrupt_data();
    void read_storedEntryDamaged_isCorrupt();
    void open_errnoLeftAtOutOfMemory_listsTheArchive();
    void open_rar5Solid_listingKeepsTheContents();
    void open_rar5SolidForItsCover_keepsThePagesOfTheArchiveRead();
    void read_encryptedContent_listedButEncrypted_data();
    void read_encryptedContent_listedButEncrypted();
    void open_encryptedNames_isEncrypted_data();
    void open_encryptedNames_isEncrypted();
    void open_damaged_isCorrupt_data();
    void open_damaged_isCorrupt();
    void open_damagedAfterEncryptedContent_isCorrupt();
    void read_dictionaryAtTheLimit_isRead_data();
    void read_dictionaryAtTheLimit_isRead();
    void read_dictionaryOverTheLimit_isTooLarge_data();
    void read_dictionaryOverTheLimit_isTooLarge();
    void read_bcj2StreamOverTheLimit_isTooLarge();
    void open_stopRequestedWhileSkippingALargeEntry_notOpened_data();
    void open_stopRequestedWhileSkippingALargeEntry_notOpened();
    void open_compressedTarDecompressingFarMoreThanItsSize_isTooLarge_data();
    void open_compressedTarDecompressingFarMoreThanItsSize_isTooLarge();
    void open_moreHeadersThanTheLimit_isTooLarge();
    void open_tarWithADamagedHeader_listsTheEntriesAfterIt_data();
    void open_tarWithADamagedHeader_listsTheEntriesAfterIt();
    void kindOfMemoryError_message_limitOrNoMemory_data();
    void kindOfMemoryError_message_limitOrNoMemory();
    void open_7zOfMoreEntriesThanTheLimit_isTooLarge();
    void open_7zHeaderLargerThanTheLimit_isTooLarge_data();
    void open_7zHeaderLargerThanTheLimit_isTooLarge();
    void open_rarWithoutEntries_isCorrupt_data();
    void open_rarWithoutEntries_isCorrupt();
    void read_7zInOrder_onePassAfterTheListing();
    void read_damagedEntryAgain_failsWithoutDecompressingAgain();
    void read_7zBackwards_fromTheCache();
    void read_7zCacheTooSmall_dropsTheFarthest();
    void read_7zBy7Zip_anyEntry();
    void read_7zNotSolid_anyEntry();
    void read_7z_foundOutWhetherSolid_data();
    void read_7z_foundOutWhetherSolid();
    void read_7zNotSolid_furtherOnStartsAgainToGoStraightThere();
    void read_twoPlaces_eachGoesOnInAPassOfItsOwn();
    void readHead_openedAgain_keepsThePagesNearTheOneRead();
    void read_justAfterItsHead_noPassStartsAgain();
    void releaseDecompressors_read_indexKeptAndAPassStartsAgain();
    void releaseIdleDecompressors_passElsewhereUnused_letGo();
    void open_sameArchiveAgain_indexFromTheCache();
    void read_indexSharedWithTheCache_entriesNotCopied();
    void open_tarNamesInShiftJis_detected();
    void open_unicodeNamesInLatin1_asStored();
    void open_namesAfterAPaxEntry_detected();
    void open_decomposedNames_composed();
    void hasLegacyNames_tarAnd7z_whetherAnyIsNotUtf8();
    void open_stopRequestedWhileListing_notOpened();
    void open_compressedTar_isSolidAndReads();
    void read_tarCompressions_giveThePages_data();
    void read_tarCompressions_giveThePages();
    void open_compressedTarCutShort_listsWhatIsBefore();
    void open_readFailsWhileListingACompressedTar_failsAndListsAllOnceReadable();
    void open_readFailsWhileListingARar_failsAndListsAllOnceReadable();
    void read_readFailsInASolidArchive_isTriedAgain();
    void read_readFailsWithinACompressedRar5Page_isTriedAgain();
    void read_largerThanTheLimit_isTooLarge();
    void open_namesBeyondTheLimit_isTooLarge();
    void readHead_entry_givesTheStart();
    void read_folder_isNotAFile();

private:
    static QString Data(const QString& name)
    {
        return QStringLiteral(TSUZUKU_SOURCE_DIR "/tests/archives/") + name;
    }
    static std::unique_ptr<LibarchiveReader> OpenFile(const QString& path, ArchiveFormat format,
                                                      VfsError* error = nullptr)
    {
        VfsError ignored;
        return LibarchiveReader::Open(QFileInfo(path), format, {}, error ? error : &ignored);
    }
    static std::unique_ptr<LibarchiveReader> OpenBytes(const QByteArray& bytes,
                                                       ArchiveFormat format,
                                                       VfsError* error = nullptr)
    {
        VfsError ignored;
        return LibarchiveReader::Open(bytes, QStringLiteral("D:/test"), format, {},
                                      error ? error : &ignored);
    }
    static QStringList Names(const LibarchiveReader& reader)
    {
        QStringList names;
        for (const ArchiveEntry& entry : reader.GetEntries()) {
            names << entry.name;
        }
        return names;
    }
    static qsizetype IndexOf(const LibarchiveReader& reader, const QString& name)
    {
        return Names(reader).indexOf(name);
    }
    // count pages of size bytes, named 01.jpg on, of random bytes: 7z cannot
    // shrink them, as it cannot shrink scanned pages.
    static QList<LibarchiveEntry> Pages(int count, int size)
    {
        QList<LibarchiveEntry> pages;
        for (int i = 1; i <= count; ++i) {
            QByteArray data(size, Qt::Uninitialized);
            for (char& byte : data) {
                byte = char(QRandomGenerator::global()->bounded(256));
            }
            pages.append(LibarchiveEntry{
                .name = QStringLiteral("%1.jpg").arg(i, 2, 10, QLatin1Char('0')), .data = data});
        }
        return pages;
    }
    // The rows of a TAR with 4 MiB to go past before its next entry, as each
    // kind of header has it; not compressed yet (docs/milestones/
    // M33.5-bug-fixes.md).
    static void SkippedEntries()
    {
        QTest::addColumn<QByteArray>("tar");
        constexpr qint64 kSize = 4 * 1024 * 1024;
        const QByteArray skipped(kSize, '\0');
        const QByteArray after = TarHeader("02.jpg", 1, '0') + QByteArray(1, '2') +
                                 QByteArray(511, '\0') + QByteArray(1024, '\0');
        QTest::newRow("file") << TarHeader("01.jpg", kSize, '0') + skipped + after;
        QTest::newRow("name ending in a slash") << TarHeader("01/", kSize, '0') + skipped + after;
        QTest::newRow("GNU's incremental folder") << TarHeader("01", kSize, 'D') + skipped + after;
        QTest::newRow("GNU's long name")
            << TarHeader("././@LongLink", kSize, 'L') + skipped + after;
        // Said to be larger than libarchive takes (1 GiB): it skips as much.
        QTest::newRow("pax header")
            << TarHeader("PaxHeaders/01.jpg", (qint64(1) << 30) + 1, 'x') + skipped + after;
    }
    // The archive at path in the ArchiveDataCache, as LibarchiveReader keys it.
    static QString KeyOf(const QString& path)
    {
        const QFileInfo file(path);
        return ArchiveDataCache::KeyOf(file.absoluteFilePath(), file.size(),
                                       file.lastModified(QTimeZone::UTC).toMSecsSinceEpoch());
    }
    QString WriteFile(const QString& name, const QByteArray& bytes)
    {
        const QString path = folder_->filePath(name);
        QFile file(path);
        if (!file.open(QIODevice::WriteOnly)) {
            return QString();
        }
        file.write(bytes);
        return path;
    }

    std::unique_ptr<QTemporaryDir> folder_;
};

void TestLibarchiveReader::init()
{
    folder_ = std::make_unique<QTemporaryDir>();
    QVERIFY(folder_->isValid());
    ArchiveDataCache::Instance().Clear();
    ArchiveDataCache::Instance().SetMaxBytes(ArchiveDataCache::kDefaultMaxBytes);
}

void TestLibarchiveReader::cleanup()
{
    ArchiveDataCache::Instance().Clear();
    ArchiveDataCache::Instance().SetMaxBytes(ArchiveDataCache::kDefaultMaxBytes);
    folder_.reset();
}

void TestLibarchiveReader::open_rar4_listsFilesAndFoldersWithoutLinks()
{
    VfsError error;
    const auto reader = OpenFile(Data(QStringLiteral("libarchive/test_read_format_rar.rar")),
                                 ArchiveFormat::Rar, &error);
    QVERIFY2(reader, qPrintable(error.detail));
    QCOMPARE(reader->GetFormat(), QStringLiteral("RAR"));
    QVERIFY(!reader->IsSolid());
    // The link testlink is not a page: left out.
    QCOMPARE(Names(*reader),
             (QStringList{QStringLiteral("test.txt"), QStringLiteral("testdir/test.txt"),
                          QStringLiteral("testdir"), QStringLiteral("testemptydir")}));
    const QList<ArchiveEntry>& entries = reader->GetEntries();
    QVERIFY(!entries[0].folder);
    QCOMPARE(entries[0].size, 20);
    QVERIFY(entries[0].modified.isValid());
    QVERIFY(entries[2].folder);
    QVERIFY(entries[3].folder);
}

void TestLibarchiveReader::read_rar4_givesTheContent()
{
    const auto reader =
        OpenFile(Data(QStringLiteral("libarchive/test_read_format_rar.rar")), ArchiveFormat::Rar);
    QVERIFY(reader);
    for (const QString& name : {QStringLiteral("test.txt"), QStringLiteral("testdir/test.txt")}) {
        const VfsData data = reader->Read(IndexOf(*reader, name), 1000);
        QVERIFY2(!data.error, qPrintable(data.error ? data.error->detail : QString()));
        QCOMPARE(data.bytes, QByteArray("test text document\r\n"));
    }
}

void TestLibarchiveReader::open_rar4UnicodeNames_asStored()
{
    const auto reader = OpenFile(
        Data(QStringLiteral("libarchive/test_read_format_rar_unicode.rar")), ArchiveFormat::Rar);
    QVERIFY(reader);
    const QStringList names = Names(*reader);
    QVERIFY2(names.contains(QStringLiteral("表だよ/新しいフォルダ/新規テキスト ドキュメント.txt")),
             qPrintable(names.join(u'\n')));
    QVERIFY(names.contains(QStringLiteral("表だよ")));
    const ArchiveEntry& entry = reader->GetEntries()[IndexOf(
        *reader, QStringLiteral("表だよ/漢字長いファイル名long-filename-in-漢字.txt"))];
    QVERIFY(entry.name_complete);
    QCOMPARE(entry.size, 5);
}

void TestLibarchiveReader::open_rar4NameAsBytes_decodedAsUtf8()
{
    // One name is stored as bytes (UTF-8), not in RAR's Unicode: decoded as
    // ZIP names are.
    const auto reader = OpenFile(
        Data(QStringLiteral("libarchive/test_read_format_rar_unicode.rar")), ArchiveFormat::Rar);
    QVERIFY(reader);
    const qsizetype index = IndexOf(*reader, QStringLiteral("abcdefghijklmnopqrsテスト.txt"));
    QVERIFY2(index >= 0, qPrintable(Names(*reader).join(u'\n')));
    QCOMPARE(reader->GetEntries()[index].name_encoding, FilenameDecoder::Encoding::Utf8);
    QCOMPARE(reader->GetEntries()[index].raw_name,
             QByteArray("abcdefghijklmnopqrs\xE3\x83\x86\xE3\x82\xB9\xE3\x83\x88.txt"));
}

void TestLibarchiveReader::open_rar4NameThatCannotBeRead_listedByItsPlace()
{
    // A name marked Unicode that is not UTF-8 (made so, or by a faulty
    // tool): libarchive gives none. Listed by its place in the archive and
    // marked, for the error list (M31.5, ARC-06: left out, its page gone).
    const auto reader =
        OpenFile(Data(QStringLiteral("rar4-unreadable-name.rar")), ArchiveFormat::Rar);
    QVERIFY(reader);
    const QList<ArchiveEntry>& entries = reader->GetEntries();
    QCOMPARE(entries.size(), 2);
    QCOMPARE(entries[0].name, QStringLiteral("001.txt"));
    QVERIFY(!entries[0].name_unreadable);
    QCOMPARE(entries[1].name, QStringLiteral("\uFFFD 2"));
    QVERIFY(entries[1].name_unreadable);
    QCOMPARE(reader->Read(1, 100).bytes, QByteArray("page 2"));
}

void TestLibarchiveReader::open_rar4ShiftJisNames_secondBytes5cKept()
{
    // RAR 4 without its Unicode names: libarchive turns the separators ('\')
    // into '/', and with them the second bytes of 表 (95 5C), ソ and 能. Back
    // as stored, then decoded; the separator '/' again
    // (tests/archives/README.md).
    const auto reader = OpenFile(Data(QStringLiteral("rar4-shift-jis.rar")), ArchiveFormat::Rar);
    QVERIFY(reader);
    QCOMPARE(reader->GetNameEncoding(), FilenameDecoder::Encoding::ShiftJis);
    QCOMPARE(Names(*reader),
             (QStringList{QStringLiteral("表紙.txt"), QStringLiteral("ソ/能.txt")}));
    QCOMPARE(reader->Read(1, 100).bytes, QByteArray("page\n"));
}

void TestLibarchiveReader::open_rar5_listsAndReadsEveryEntry()
{
    const auto reader =
        OpenFile(Data(QStringLiteral("libarchive/test_read_format_rar5_multiple_files.rar")),
                 ArchiveFormat::Rar);
    QVERIFY(reader);
    QVERIFY(!reader->IsSolid());
    QCOMPARE(Names(*reader),
             (QStringList{QStringLiteral("test1.bin"), QStringLiteral("test2.bin"),
                          QStringLiteral("test3.bin"), QStringLiteral("test4.bin")}));
    // Backwards: a non-solid archive starts again and skips what is before.
    for (const qsizetype index : {3, 0, 2, 1}) {
        const VfsData data = reader->Read(index, 1 << 20);
        QVERIFY2(!data.error, qPrintable(data.error ? data.error->detail : QString()));
        QCOMPARE(data.bytes.size(), 4096);
    }
    const auto stored = OpenFile(
        Data(QStringLiteral("libarchive/test_read_format_rar5_stored.rar")), ArchiveFormat::Rar);
    QVERIFY(stored);
    QCOMPARE(stored->Read(0, 1000).bytes, QByteArray("hello libarchive test suite!\n"));
}

void TestLibarchiveReader::open_rar5UnicodeNames_asStored()
{
    const auto reader = OpenFile(
        Data(QStringLiteral("libarchive/test_read_format_rar5_unicode.rar")), ArchiveFormat::Rar);
    QVERIFY(reader);
    QVERIFY2(Names(*reader).contains(QStringLiteral("\U0001F44B\U0001F30E.txt")),
             qPrintable(Names(*reader).join(u'\n')));
}

void TestLibarchiveReader::read_storedEntryDamaged_isCorrupt_data()
{
    QTest::addColumn<QString>("file");
    QTest::addColumn<QByteArray>("content");
    QTest::addColumn<QString>("after");

    // test.txt, then testdir/test.txt of the same content.
    QTest::newRow("RAR 4") << QStringLiteral("libarchive/test_read_format_rar.rar")
                           << QByteArray("test text document\r\n")
                           << QStringLiteral("testdir/test.txt");
    QTest::newRow("RAR 5") << QStringLiteral("libarchive/test_read_format_rar5_stored.rar")
                           << QByteArray("hello libarchive test suite!\n") << QString();
}

void TestLibarchiveReader::read_storedEntryDamaged_isCorrupt()
{
    // An entry stored without compression, one of its bytes changed: its
    // CRC tells, as it does for a compressed one (libarchive checked it only
    // for compressed ones, vcpkg-ports/libarchive).
    QFETCH(QString, file);
    QFETCH(QByteArray, content);
    QFETCH(QString, after);
    QFile archive(Data(file));
    QVERIFY(archive.open(QIODevice::ReadOnly));
    QByteArray bytes = archive.readAll();
    const qsizetype at = bytes.indexOf(content);
    QVERIFY(at > 0);
    bytes[at + 5] = char(bytes[at + 5] ^ 0x01);
    const auto reader = OpenBytes(bytes, ArchiveFormat::Rar);
    QVERIFY(reader);

    const VfsData damaged = reader->Read(0, 1000);
    QVERIFY2(damaged.error, damaged.bytes.constData());
    QCOMPARE(damaged.error->kind, VfsError::Kind::DataCorrupt);
    QVERIFY2(damaged.error->detail.contains(QStringLiteral("CRC")),
             qPrintable(damaged.error->detail));
    if (!after.isEmpty()) {
        // The ones after it are read.
        const VfsData data = reader->Read(IndexOf(*reader, after), 1000);
        QVERIFY2(!data.error, qPrintable(data.error ? data.error->detail : QString()));
        QCOMPARE(data.bytes, content);
    }
}

void TestLibarchiveReader::open_errnoLeftAtOutOfMemory_listsTheArchive()
{
    // An allocation that failed before on the thread leaves errno at
    // ENOMEM. libarchive ends the process (exit(1)) when a name it converts
    // cannot be converted while errno is ENOMEM: in Windows' C locale, RAR 5's
    // and 7z's names beyond Latin-1 (M17's review).
    errno = ENOMEM;
    const auto rar5 = OpenFile(Data(QStringLiteral("libarchive/test_read_format_rar5_unicode.rar")),
                               ArchiveFormat::Rar);
    QVERIFY(rar5);
    QVERIFY(Names(*rar5).contains(QStringLiteral("\U0001F44B\U0001F30E.txt")));
    errno = ENOMEM;
    const auto seven_zip = OpenBytes(
        WriteLibarchive(LibarchiveFormat::SevenZip,
                        {LibarchiveEntry{.name = QStringLiteral("表紙.jpg"), .data = "p"}}),
        ArchiveFormat::SevenZip);
    QVERIFY(seven_zip);
    QCOMPARE(Names(*seven_zip), QStringList{QStringLiteral("表紙.jpg")});
}

void TestLibarchiveReader::open_rar5Solid_listingKeepsTheContents()
{
    // A solid RAR 5 decompresses what it skips: the listing keeps it, and
    // reading after starts no other pass.
    const QString path = WriteFile(QStringLiteral("solid.rar"), [] {
        QFile file(
            Data(QStringLiteral("libarchive/test_read_format_rar5_multiple_files_solid.rar")));
        return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
    }());
    const auto reader = OpenFile(path, ArchiveFormat::Rar);
    QVERIFY(reader);
    QVERIFY(reader->IsSolid());
    QCOMPARE(reader->GetPassCount(), 1);
    for (const qsizetype index : {3, 1, 0, 2}) {
        const VfsData data = reader->Read(index, 1 << 20);
        QVERIFY2(!data.error, qPrintable(data.error ? data.error->detail : QString()));
        QCOMPARE(data.bytes.size(), 4096);
    }
    QCOMPARE(reader->GetPassCount(), 1);
}

void TestLibarchiveReader::open_rar5SolidForItsCover_keepsThePagesOfTheArchiveRead()
{
    // Listing a solid RAR 5 decompresses all of it (for its cover, in the
    // thumbnails): what that keeps goes before the pages of the archive being
    // read, not after them (M17's review).
    ArchiveDataCache::Instance().SetMaxBytes(4 * 4096);  // 4 pages
    const QList<LibarchiveEntry> pages = Pages(10, 4096);
    const QString path =
        WriteFile(QStringLiteral("pages.7z"), WriteLibarchive(LibarchiveFormat::SevenZip, pages));
    const auto reader = OpenFile(path, ArchiveFormat::SevenZip);
    QVERIFY(reader);
    QCOMPARE(reader->Read(6, 1 << 20).bytes, pages[6].data);  // 3 to 6 kept: full
    const QString rar = WriteFile(QStringLiteral("solid.rar"), [] {
        QFile file(
            Data(QStringLiteral("libarchive/test_read_format_rar5_multiple_files_solid.rar")));
        return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
    }());
    QVERIFY(OpenFile(rar, ArchiveFormat::Rar));  // 4 entries of 4096 bytes
    for (const int position : {3, 4, 5, 6}) {    // a 7z of files: positions as indexes
        QVERIFY2(ArchiveDataCache::Instance().Contains(KeyOf(path), position),
                 qPrintable(QString::number(position)));
    }
}

void TestLibarchiveReader::read_encryptedContent_listedButEncrypted_data()
{
    QTest::addColumn<QString>("file");
    QTest::addColumn<ArchiveFormat>("format");
    QTest::addColumn<QString>("name");
    QTest::addColumn<QString>("detail");
    QTest::newRow("rar 4") << QStringLiteral("libarchive/test_read_format_rar_encryption_data.rar")
                           << ArchiveFormat::Rar << QStringLiteral("foo.txt")
                           << QStringLiteral("RAR");
    QTest::newRow("rar 5") << QStringLiteral("libarchive/test_read_format_rar5_encrypted.rar")
                           << ArchiveFormat::Rar << QStringLiteral("b.txt")
                           << QStringLiteral("RAR");
    QTest::newRow("7z") << QStringLiteral("encrypted-data.7z") << ArchiveFormat::SevenZip
                        << QStringLiteral("01.txt") << QStringLiteral("7z");
}

void TestLibarchiveReader::read_encryptedContent_listedButEncrypted()
{
    QFETCH(QString, file);
    QFETCH(ArchiveFormat, format);
    QFETCH(QString, name);
    QFETCH(QString, detail);
    const auto reader = OpenFile(Data(file), format);
    QVERIFY(reader);
    const qsizetype index = IndexOf(*reader, name);
    QVERIFY(index >= 0);
    QVERIFY(reader->GetEntries()[index].encrypted);
    const VfsData data = reader->Read(index, 1 << 20);
    QVERIFY(data.error);
    QCOMPARE(data.error->kind, VfsError::Kind::Encrypted);
    QCOMPARE(data.error->detail, detail);  // the format, for the message
    QCOMPARE(data.error->path.inner, name);
}

void TestLibarchiveReader::open_encryptedNames_isEncrypted_data()
{
    QTest::addColumn<QString>("file");
    QTest::addColumn<ArchiveFormat>("format");
    QTest::addColumn<QString>("detail");
    QTest::newRow("rar 4") << QStringLiteral(
                                  "libarchive/test_read_format_rar_encryption_header.rar")
                           << ArchiveFormat::Rar << QStringLiteral("RAR");
    QTest::newRow("rar 5") << QStringLiteral(
                                  "libarchive/test_read_format_rar5_encrypted_filenames.rar")
                           << ArchiveFormat::Rar << QStringLiteral("RAR");
    QTest::newRow("7z") << QStringLiteral("encrypted-names.7z") << ArchiveFormat::SevenZip
                        << QStringLiteral("7z");
}

void TestLibarchiveReader::open_encryptedNames_isEncrypted()
{
    QFETCH(QString, file);
    QFETCH(ArchiveFormat, format);
    QFETCH(QString, detail);
    VfsError error;
    QVERIFY(!OpenFile(Data(file), format, &error));
    QCOMPARE(error.kind, VfsError::Kind::Encrypted);
    QCOMPARE(error.detail, detail);
    QCOMPARE(error.path, (VfsPath{Data(file), QString()}));
}

void TestLibarchiveReader::open_damaged_isCorrupt_data()
{
    QTest::addColumn<QString>("file");
    QTest::newRow("rar 4") << QStringLiteral("libarchive/test_read_format_rar_invalid1.rar");
    QTest::newRow("rar 5") << QStringLiteral("libarchive/test_read_format_rar5_truncated_huff.rar");
}

void TestLibarchiveReader::open_damaged_isCorrupt()
{
    QFETCH(QString, file);
    VfsError error;
    const auto reader = OpenFile(Data(file), ArchiveFormat::Rar, &error);
    if (reader) {
        // Listed: reading what it lists says it is damaged.
        bool damaged = false;
        for (qsizetype i = 0; i < reader->GetEntries().size(); ++i) {
            const VfsData data = reader->Read(i, 1 << 20);
            damaged = damaged || (data.error && (data.error->kind == VfsError::Kind::Corrupt ||
                                                 data.error->kind == VfsError::Kind::DataCorrupt));
        }
        QVERIFY(damaged);
        return;
    }
    QCOMPARE(error.kind, VfsError::Kind::Corrupt);
    QVERIFY(!error.detail.isEmpty());  // libarchive's message
}

void TestLibarchiveReader::open_damagedAfterEncryptedContent_isCorrupt()
{
    // Content encrypted is not names encrypted: a damaged header after such
    // an entry is damage (M17's review: it was taken for encrypted names).
    QFile file(Data(QStringLiteral("libarchive/test_read_format_rar_encryption_data.rar")));
    QVERIFY(file.open(QIODevice::ReadOnly));
    QByteArray bytes = file.readAll();
    bytes[0x63] = char(bytes[0x63] ^ 0xFF);  // the CRC of the second file's header
    VfsError error;
    QVERIFY(!OpenBytes(bytes, ArchiveFormat::Rar, &error));
    QCOMPARE(error.kind, VfsError::Kind::Corrupt);
    QCOMPARE(error.detail, QStringLiteral("Header CRC error"));
}

void TestLibarchiveReader::read_dictionaryAtTheLimit_isRead_data()
{
    // 7-Zip's largest preset (Ultra) asks for 256 MiB: read
    // (vcpkg-ports/libarchive; the files: tests/archives/README.md).
    QTest::addColumn<QString>("file");
    QTest::addColumn<ArchiveFormat>("format");
    QTest::newRow("7z LZMA2") << QStringLiteral("dictionary-256mib.7z") << ArchiveFormat::SevenZip;
    QTest::newRow("7z PPMd") << QStringLiteral("ppmd-256mib.7z") << ArchiveFormat::SevenZip;
    QTest::newRow("tar.xz") << QStringLiteral("dictionary-256mib.tar.xz") << ArchiveFormat::Tar;
}

void TestLibarchiveReader::read_dictionaryAtTheLimit_isRead()
{
    QFETCH(QString, file);
    QFETCH(ArchiveFormat, format);
    VfsError error;
    const auto reader = OpenFile(Data(file), format, &error);
    QVERIFY2(reader, qPrintable(error.ToLogString()));
    QCOMPARE(Names(*reader), (QStringList{QStringLiteral("01.txt"), QStringLiteral("02.txt"),
                                          QStringLiteral("03.txt")}));
    for (const qsizetype index : {0, 1, 2}) {
        const VfsData data = reader->Read(index, 1000);
        QVERIFY2(!data.error, qPrintable(data.error ? data.error->ToLogString() : QString()));
        QCOMPARE(data.bytes, QStringLiteral("page %1 content\n").arg(index + 1).toLatin1());
    }
}

void TestLibarchiveReader::read_dictionaryOverTheLimit_isTooLarge_data()
{
    // Larger ones are refused before they are allocated, instead of up to
    // 4 GiB kept while the archive is read (vcpkg-ports/libarchive). A
    // compressed TAR is decompressed to be listed: it cannot be opened.
    QTest::addColumn<QString>("file");
    QTest::addColumn<ArchiveFormat>("format");
    QTest::addColumn<bool>("listed");
    QTest::newRow("7z LZMA2 384 MiB")
        << QStringLiteral("dictionary-384mib.7z") << ArchiveFormat::SevenZip << true;
    QTest::newRow("7z LZMA2 4 GiB")
        << QStringLiteral("dictionary-4gib.7z") << ArchiveFormat::SevenZip << true;
    QTest::newRow("7z PPMd 257 MiB")
        << QStringLiteral("ppmd-257mib.7z") << ArchiveFormat::SevenZip << true;
    QTest::newRow("tar.xz 384 MiB")
        << QStringLiteral("dictionary-384mib.tar.xz") << ArchiveFormat::Tar << false;
}

void TestLibarchiveReader::read_dictionaryOverTheLimit_isTooLarge()
{
    QFETCH(QString, file);
    QFETCH(ArchiveFormat, format);
    QFETCH(bool, listed);
    VfsError error;
    const auto reader = OpenFile(Data(file), format, &error);
    if (!listed) {
        QVERIFY(!reader);
        QCOMPARE(error.kind, VfsError::Kind::TooLarge);
        return;
    }
    QVERIFY2(reader, qPrintable(error.ToLogString()));
    const VfsData data = reader->Read(0, 1000);
    QVERIFY(data.error);
    QCOMPARE(data.error->kind, VfsError::Kind::TooLarge);
}

void TestLibarchiveReader::read_bcj2StreamOverTheLimit_isTooLarge()
{
    // A BCJ2 folder as 7zr writes it: the jump, call and main streams
    // decompressed by LZMA, then BCJ2. The call and jump streams are decoded
    // into memory whole, as large as the header says: at most as large as a
    // dictionary (docs/milestones/M31-bug-fixes.md, vcpkg-ports/libarchive).
    const QByteArray lzma("\x23\x03\x01\x01\x05\x5D\x00\x00\x01\x00", 10);  // a 64 KiB dictionary
    const QByteArray folder =
        SevenZipNumber(4) + lzma + lzma + lzma + QByteArray("\x14\x03\x03\x01\x1B", 5) +
        SevenZipNumber(4) + SevenZipNumber(1) +                                          // BCJ2
        SevenZipNumber(5) + SevenZipNumber(0) + SevenZipNumber(4) + SevenZipNumber(1) +  // bound:
        SevenZipNumber(3) + SevenZipNumber(2) +  // jump, call, main into BCJ2
        SevenZipNumber(2) + SevenZipNumber(6) + SevenZipNumber(1) + SevenZipNumber(0);  // packed
    constexpr quint64 kLarger = 256 * 1024 * 1024 + 1;
    QByteArray name;
    for (const QChar c : QStringLiteral("001.jpg")) {
        name += LittleEndian(c.unicode(), 2);
    }
    const QByteArray header =
        QByteArray("\x01\x04\x06", 3) + SevenZipNumber(0) + SevenZipNumber(4) +  // kPackInfo
        QByteArray("\x09", 1) + SevenZipNumber(16) + SevenZipNumber(16) + SevenZipNumber(16) +
        SevenZipNumber(16) + QByteArray("\x00", 1) + QByteArray("\x07\x0B", 2) + SevenZipNumber(1) +
        QByteArray("\x00", 1) + folder +                                        // kUnPackInfo
        QByteArray("\x0C", 1) + SevenZipNumber(16) + SevenZipNumber(kLarger) +  // jump, call,
        SevenZipNumber(16) + SevenZipNumber(16) + QByteArray("\x00", 1) +       // main, the file
        QByteArray("\x08\x00\x00", 3) +  // kSubStreamsInfo: one stream (an entry) per folder
        QByteArray("\x05", 1) + SevenZipNumber(1) +  // kFilesInfo
        QByteArray("\x11", 1) + SevenZipNumber(1 + name.size() + 2) + QByteArray("\x00", 1) + name +
        QByteArray("\x00\x00\x00\x00", 4);
    VfsError error;
    const auto reader =
        OpenBytes(SevenZip(QByteArray(64, '\xFF'), header), ArchiveFormat::SevenZip, &error);
    QVERIFY2(reader, qPrintable(error.ToLogString()));
    const VfsData data = reader->Read(0, 1000);
    QVERIFY(data.error);
    QVERIFY2(data.error->kind == VfsError::Kind::TooLarge, qPrintable(data.error->ToLogString()));
}

void TestLibarchiveReader::open_stopRequestedWhileSkippingALargeEntry_notOpened_data()
{
    SkippedEntries();
}

void TestLibarchiveReader::open_stopRequestedWhileSkippingALargeEntry_notOpened()
{
    // An entry too large for the cache is not kept, but decompressed to go on:
    // in blocks, asked to stop after each, instead of in one go that cannot
    // be stopped (docs/milestones/M31-bug-fixes.md); and so is what libarchive
    // goes past by itself (docs/milestones/M33.5-bug-fixes.md).
    QFETCH(QByteArray, tar);
    ArchiveDataCache& cache = ArchiveDataCache::Instance();
    const qint64 max_bytes = cache.GetMaxBytes();
    const auto restore = qScopeGuard([&cache, max_bytes] { cache.SetMaxBytes(max_bytes); });
    cache.Clear();
    cache.SetMaxBytes(1024 * 1024);  // entries of more than 256 KiB not kept
    const QString path = WriteFile(QStringLiteral("large.tar.gz"), test::Gzip(tar));
    int asked = 0;
    ListingTurn turn;
    turn.stop = [&asked] {
        return ++asked >= 10;
    };
    VfsError error;
    QVERIFY(!LibarchiveReader::Open(QFileInfo(path), ArchiveFormat::Tar, {}, &error, turn));
    QCOMPARE(asked, 10);
}

void TestLibarchiveReader::open_compressedTarDecompressingFarMoreThanItsSize_isTooLarge_data()
{
    SkippedEntries();
}

void TestLibarchiveReader::open_compressedTarDecompressingFarMoreThanItsSize_isTooLarge()
{
    // A small file can decompress to terabytes: listing one decompressed to be
    // listed decompresses at most 1 GiB or 100 times its size, the larger
    // (docs/milestones/M31-bug-fixes.md); here at most 1 MiB. What libarchive
    // goes past by itself counts too (docs/milestones/M33.5-bug-fixes.md).
    QFETCH(QByteArray, tar);
    LibarchiveReader::SetListingBudgetForTesting(1024 * 1024);
    const auto restore = qScopeGuard([] { LibarchiveReader::SetListingBudgetForTesting(0); });
    ArchiveDataCache::Instance().Clear();
    const QString path = WriteFile(QStringLiteral("zeros.tar.gz"), test::Gzip(tar));
    VfsError error;
    QVERIFY(!LibarchiveReader::Open(QFileInfo(path), ArchiveFormat::Tar, {}, &error));
    QVERIFY2(error.kind == VfsError::Kind::TooLarge, qPrintable(error.ToLogString()));
}

void TestLibarchiveReader::open_moreHeadersThanTheLimit_isTooLarge()
{
    // Links and devices give no pages, but count as entries: as many headers
    // as entries at most (docs/milestones/M31-bug-fixes.md). A TAR of
    // symbolic links, the same header again and again.
    QByteArray link(512, '\0');  // the fields not written are zeros
    const auto put = [&link](qsizetype at, const char* text) {
        link.replace(at, qsizetype(qstrlen(text)), text);
    };
    put(0, "a.jpg");          // name
    put(100, "0000644");      // mode
    put(108, "0000000");      // owner
    put(116, "0000000");      // group
    put(124, "00000000000");  // size
    put(136, "00000000000");  // time
    put(148, "        ");     // the checksum, as spaces to work it out
    put(156, "2");            // a symbolic link
    put(157, "b.jpg");        // to
    put(257, "ustar");
    put(263, "00");
    int sum = 0;
    for (const char c : std::as_const(link)) {
        sum += static_cast<uchar>(c);
    }
    put(148, QByteArray::number(sum, 8).rightJustified(6, '0').constData());
    link[154] = '\0';
    const QByteArray tar =
        link.repeated(LibarchiveReader::kMaxEntries + 1) + QByteArray(1024, '\0');
    VfsError error;
    QVERIFY(!OpenBytes(tar, ArchiveFormat::Tar, &error));
    QCOMPARE(error.kind, VfsError::Kind::TooLarge);
}

void TestLibarchiveReader::open_tarWithADamagedHeader_listsTheEntriesAfterIt_data()
{
    QTest::addColumn<bool>("compressed");
    QTest::newRow("not compressed") << false;
    QTest::newRow("gzip") << true;
}

void TestLibarchiveReader::open_tarWithADamagedHeader_listsTheEntriesAfterIt()
{
    // A header whose checksum is wrong: libarchive looks for the next one
    // block by block, and the entries after it are listed, as they were in
    // 1.5.0 (docs/milestones/M33.5-bug-fixes.md).
    QFETCH(bool, compressed);
    QByteArray tar = WriteLibarchive(LibarchiveFormat::Tar, Pages(4, 5000));
    const qsizetype second = 512 + 5120;  // after the first header and its data, in blocks
    QCOMPARE(tar.mid(second, 6), QByteArray("02.jpg"));
    tar[second + 148] = char(tar.at(second + 148) ^ 1);  // its checksum
    const QString path =
        WriteFile(compressed ? QStringLiteral("damaged.tar.gz") : QStringLiteral("damaged.tar"),
                  compressed ? test::Gzip(tar) : tar);
    VfsError error;
    const auto reader = OpenFile(path, ArchiveFormat::Tar, &error);
    QVERIFY2(reader, qPrintable(error.ToLogString()));
    QCOMPARE(Names(*reader), (QStringList{QStringLiteral("01.jpg"), QStringLiteral("03.jpg"),
                                          QStringLiteral("04.jpg")}));
}

void TestLibarchiveReader::kindOfMemoryError_message_limitOrNoMemory_data()
{
    // docs/milestones/M18.5-memory.md, 工作項目 6: libarchive says ENOMEM for
    // both; only the limits of vcpkg-ports/libarchive are "too large" (8 7z
    // archives' covers in 1 GB said so, as if the archives were at fault).
    QTest::addColumn<QString>("message");
    QTest::addColumn<VfsError::Kind>("kind");
    QTest::newRow("7z's dictionary")
        << QStringLiteral("LZMA dictionary larger than 256 MiB") << VfsError::Kind::TooLarge;
    QTest::newRow("7z's BCJ2 stream")
        << QStringLiteral("7-Zip BCJ2 stream larger than 256 MiB") << VfsError::Kind::TooLarge;
    QTest::newRow("PPMd") << QStringLiteral("PPMd memory larger than 256 MiB")
                          << VfsError::Kind::TooLarge;
    QTest::newRow("xz's memory limit")
        << QStringLiteral("Lzma library error: Out of memory") << VfsError::Kind::TooLarge;
    QTest::newRow("7z's entries") << QStringLiteral("7-Zip archive of more than 100000 entries")
                                  << VfsError::Kind::TooLarge;
    QTest::newRow("7z's header") << QStringLiteral("7-Zip header larger than 64 MiB")
                                 << VfsError::Kind::TooLarge;
    QTest::newRow("liblzma could not allocate")
        << QStringLiteral("Lzma library error: Cannot allocate memory")
        << VfsError::Kind::OutOfMemory;
    QTest::newRow("libarchive could not allocate")
        << QStringLiteral("Can't allocate data for decompression") << VfsError::Kind::OutOfMemory;
    QTest::newRow("no message") << QString() << VfsError::Kind::OutOfMemory;
}

void TestLibarchiveReader::kindOfMemoryError_message_limitOrNoMemory()
{
    QFETCH(QString, message);
    QFETCH(VfsError::Kind, kind);
    QCOMPARE(LibarchiveReader::KindOfMemoryError(message), kind);
}

void TestLibarchiveReader::open_7zOfMoreEntriesThanTheLimit_isTooLarge()
{
    // Refused as its header is read, before the header's tables are
    // allocated (vcpkg-ports/libarchive): as many as are read at most.
    const QByteArray header = QByteArray("\x01\x05", 2) +  // kHeader, kFilesInfo
                              SevenZipNumber(LibarchiveReader::kMaxEntries + 1) +
                              QByteArray("\x00\x00", 2);
    VfsError error;
    QVERIFY(!OpenBytes(SevenZip({}, header), ArchiveFormat::SevenZip, &error));
    QCOMPARE(error.kind, VfsError::Kind::TooLarge);
}

void TestLibarchiveReader::open_7zHeaderLargerThanTheLimit_isTooLarge_data()
{
    // Its blocks are read whole (vcpkg-ports/libarchive).
    QTest::addColumn<QByteArray>("archive");
    constexpr qint64 kLarger = 64 * 1024 * 1024 + 1;
    QTest::newRow("as stored") << SevenZip({}, QByteArray("\x01\x00", 2), kLarger);
    // Copied from a packed stream of 16 bytes.
    const QByteArray encoded =
        QByteArray("\x17\x06", 2) + SevenZipNumber(0) + SevenZipNumber(1) +  // kPackInfo
        QByteArray("\x09", 1) + SevenZipNumber(16) + QByteArray("\x00", 1) +
        QByteArray("\x07\x0B", 2) + SevenZipNumber(1) + QByteArray("\x00", 1) +  // kUnPackInfo
        SevenZipNumber(1) + QByteArray("\x01\x00", 2) +                          // one Copy coder
        QByteArray("\x0C", 1) + SevenZipNumber(kLarger) + QByteArray("\x00\x00", 2);
    QTest::newRow("once decoded") << SevenZip(QByteArray(16, '\xFF'), encoded);
}

void TestLibarchiveReader::open_7zHeaderLargerThanTheLimit_isTooLarge()
{
    QFETCH(QByteArray, archive);
    VfsError error;
    QVERIFY(!OpenBytes(archive, ArchiveFormat::SevenZip, &error));
    QCOMPARE(error.kind, VfsError::Kind::TooLarge);
}

void TestLibarchiveReader::open_rarWithoutEntries_isCorrupt_data()
{
    // libarchive takes a RAR 5 cut short in its first header for an archive
    // without entries: damaged, not empty.
    QTest::addColumn<QByteArray>("bytes");
    QFile file(Data(QStringLiteral("libarchive/test_read_format_rar5_multiple_files.rar")));
    QVERIFY(file.open(QIODevice::ReadOnly));
    QTest::newRow("rar 5 cut short") << file.read(40);
    QTest::newRow("rar 5 signature only") << QByteArray("Rar!\x1A\x07\x01\x00", 8);
    QTest::newRow("rar 5 then other bytes") << QByteArray("Rar!\x1A\x07\x01\x00 and more", 17);
    QTest::newRow("rar 4 signature only") << QByteArray("Rar!\x1A\x07\x00", 7);
}

void TestLibarchiveReader::open_rarWithoutEntries_isCorrupt()
{
    QFETCH(QByteArray, bytes);
    VfsError error;
    QVERIFY(!OpenBytes(bytes, ArchiveFormat::Rar, &error));
    QCOMPARE(error.kind, VfsError::Kind::Corrupt);
}

void TestLibarchiveReader::read_7zInOrder_onePassAfterTheListing()
{
    const auto reader = OpenBytes(WriteLibarchive(LibarchiveFormat::SevenZip, Pages(10, 2000)),
                                  ArchiveFormat::SevenZip);
    QVERIFY(reader);
    QVERIFY(reader->IsSolid());
    QCOMPARE(reader->GetPassCount(), 1);  // the listing
    for (qsizetype index = 0; index < 10; ++index) {
        const VfsData data = reader->Read(index, 1 << 20);
        QVERIFY2(!data.error, qPrintable(data.error ? data.error->detail : QString()));
        QCOMPARE(data.bytes.size(), 2000);
    }
    QCOMPARE(reader->GetPassCount(), 2);  // reading went on
}

void TestLibarchiveReader::read_damagedEntryAgain_failsWithoutDecompressingAgain()
{
    // A damaged entry fails again at once: asked for again (the preloading
    // asks again), it was decompressed from the archive's start each time,
    // seconds in a large solid archive (M17's review).
    const QList<LibarchiveEntry> pages = Pages(5, 100'000);
    QByteArray bytes = WriteLibarchive(LibarchiveFormat::SevenZip, pages);
    // Near the end of the third page: after the 7z's start header (32 bytes),
    // the pages of random bytes are as large compressed. libarchive decodes
    // ahead by 64 KiB: the pages before stay whole.
    const qsizetype damage = 32 + 2 * 100'000 + 90'000;
    bytes[damage] = char(bytes[damage] ^ 0xFF);
    const auto reader = OpenBytes(bytes, ArchiveFormat::SevenZip);
    QVERIFY(reader);
    QCOMPARE(reader->Read(0, 1 << 20).bytes, pages[0].data);  // before the damage
    const VfsData first = reader->Read(2, 1 << 20);
    QVERIFY(first.error);
    QCOMPARE(first.error->kind, VfsError::Kind::DataCorrupt);
    const int passes = reader->GetPassCount();
    const VfsData again = reader->Read(2, 1 << 20);
    QVERIFY(again.error);
    QCOMPARE(again.error->kind, VfsError::Kind::DataCorrupt);
    QCOMPARE(reader->GetPassCount(), passes);
}

void TestLibarchiveReader::read_7zBackwards_fromTheCache()
{
    // Going to the last page decompresses those before it: kept, going back
    // reads them from memory (docs/milestones/M17-rar-7z.md, solid 壓縮檔).
    const QList<LibarchiveEntry> pages = Pages(10, 2000);
    const QString path =
        WriteFile(QStringLiteral("pages.7z"), WriteLibarchive(LibarchiveFormat::SevenZip, pages));
    const auto reader = OpenFile(path, ArchiveFormat::SevenZip);
    QVERIFY(reader);
    QCOMPARE(reader->Read(9, 1 << 20).bytes, pages[9].data);
    const int passes = reader->GetPassCount();
    for (const qsizetype index : {3, 0, 8}) {
        QCOMPARE(reader->Read(index, 1 << 20).bytes, pages[index].data);
    }
    QCOMPARE(reader->GetPassCount(), passes);
    QVERIFY(ArchiveDataCache::Instance().GetBytes() >= 10 * 2000);
}

void TestLibarchiveReader::read_7zCacheTooSmall_dropsTheFarthest()
{
    // What does not fit is dropped, the farthest from the page read first
    // (docs/milestones/M17-rar-7z.md, solid 壓縮檔): reading the last page
    // keeps those just before it; going back to the first decompresses it
    // again from the start, and drops the last page.
    ArchiveDataCache::Instance().SetMaxBytes(4 * 2000);  // 4 pages: a page is a quarter
    const QList<LibarchiveEntry> pages = Pages(10, 2000);
    const QString path =
        WriteFile(QStringLiteral("pages.7z"), WriteLibarchive(LibarchiveFormat::SevenZip, pages));
    const auto reader = OpenFile(path, ArchiveFormat::SevenZip);
    QVERIFY(reader);
    QCOMPARE(reader->Read(9, 1 << 20).bytes, pages[9].data);
    QCOMPARE(ArchiveDataCache::Instance().GetBytes(), 4 * 2000);  // 6 to 9
    const int passes = reader->GetPassCount();
    QCOMPARE(reader->Read(0, 1 << 20).bytes, pages[0].data);  // dropped: decompressed again
    QCOMPARE(reader->GetPassCount(), passes + 1);
    // Opened again: what is kept is read without decompressing.
    const auto again = OpenFile(path, ArchiveFormat::SevenZip);
    QVERIFY(again);
    QCOMPARE(again->Read(6, 1 << 20).bytes, pages[6].data);
    QCOMPARE(again->GetPassCount(), 0);  // 0 and 6 to 8 kept
    QCOMPARE(again->Read(9, 1 << 20).bytes, pages[9].data);
    QCOMPARE(again->GetPassCount(), 1);  // 9 dropped
}

void TestLibarchiveReader::read_7zBy7Zip_anyEntry()
{
    // 7-Zip's default: LZMA2, solid, one block (tests/archives/README.md).
    const auto reader = OpenFile(Data(QStringLiteral("solid.7z")), ArchiveFormat::SevenZip);
    QVERIFY(reader);
    QVERIFY(reader->IsSolid());
    QCOMPARE(Names(*reader), (QStringList{QStringLiteral("01.txt"), QStringLiteral("02.txt"),
                                          QStringLiteral("03.txt")}));
    for (const qsizetype index : {2, 0, 1}) {
        QCOMPARE(reader->Read(index, 1000).bytes,
                 QStringLiteral("page %1 content\n").arg(index + 1).toLatin1());
    }
}

void TestLibarchiveReader::read_7zNotSolid_anyEntry()
{
    const auto reader = OpenFile(Data(QStringLiteral("not-solid.7z")), ArchiveFormat::SevenZip);
    QVERIFY(reader);
    QCOMPARE(Names(*reader), (QStringList{QStringLiteral("01.txt"), QStringLiteral("02.txt"),
                                          QStringLiteral("03.txt")}));
    for (const qsizetype index : {2, 0, 1}) {
        QCOMPARE(reader->Read(index, 1000).bytes,
                 QStringLiteral("page %1 content\n").arg(index + 1).toLatin1());
    }
}

void TestLibarchiveReader::read_7z_foundOutWhetherSolid_data()
{
    // Taken as solid until an entry other than the first is read; then found
    // out from where libarchive seeks for the first file's data and the
    // last's (docs/milestones/M17-rar-7z.md, 效能).
    QTest::addColumn<QString>("file");
    QTest::addColumn<bool>("solid");
    QTest::newRow("7-Zip's default") << QStringLiteral("solid.7z") << true;
    QTest::newRow("not solid") << QStringLiteral("not-solid.7z") << false;
    // Solid in blocks (7-Zip's -mx1, or a block size; M17's review): the
    // first file and the last are in different blocks.
    QTest::newRow("several blocks") << QStringLiteral("several-blocks.7z") << true;
}

void TestLibarchiveReader::read_7z_foundOutWhetherSolid()
{
    QFETCH(QString, file);
    QFETCH(bool, solid);
    const auto reader = OpenFile(Data(file), ArchiveFormat::SevenZip);
    QVERIFY(reader);
    QVERIFY(reader->IsSolid());
    QCOMPARE(reader->Read(2, 1000).bytes, QByteArray("page 3 content\n"));
    QCOMPARE(reader->IsSolid(), solid);
    // Not solid: nothing kept, every entry read on its own.
    QCOMPARE(ArchiveDataCache::Instance().GetBytes() > 0, solid);
    // Kept with the index: opened again, it is known at once.
    const auto again = OpenFile(Data(file), ArchiveFormat::SevenZip);
    QVERIFY(again);
    QCOMPARE(again->GetPassCount(), 0);
    QCOMPARE(again->IsSolid(), solid);
}

void TestLibarchiveReader::read_7zNotSolid_furtherOnStartsAgainToGoStraightThere()
{
    // Once a pass read data, 7z decodes every block on the way: further on
    // than the next entry, a pass starts again and goes straight there.
    const auto reader = OpenFile(Data(QStringLiteral("not-solid.7z")), ArchiveFormat::SevenZip);
    QVERIFY(reader);
    QCOMPARE(reader->Read(2, 1000).bytes, QByteArray("page 3 content\n"));  // found out
    QCOMPARE(reader->Read(0, 1000).bytes, QByteArray("page 1 content\n"));
    const int passes = reader->GetPassCount();
    QCOMPARE(reader->Read(2, 1000).bytes, QByteArray("page 3 content\n"));  // over 1
    QCOMPARE(reader->GetPassCount(), passes + 1);
    // The next entry of the pass at 0: on.
    QCOMPARE(reader->Read(1, 1000).bytes, QByteArray("page 2 content\n"));
    QCOMPARE(reader->GetPassCount(), passes + 1);
}

void TestLibarchiveReader::read_twoPlaces_eachGoesOnInAPassOfItsOwn()
{
    // The page shown, and the double page's sizes read from the first page
    // (heads): two passes, neither starting again for the other; the heads
    // do not push the pages near the one shown out of the cache.
    ArchiveDataCache::Instance().SetMaxBytes(4 * 2000);  // 4 pages
    const QList<LibarchiveEntry> pages = Pages(10, 2000);
    const QString path =
        WriteFile(QStringLiteral("pages.7z"), WriteLibarchive(LibarchiveFormat::SevenZip, pages));
    const auto reader = OpenFile(path, ArchiveFormat::SevenZip);
    QVERIFY(reader);
    QCOMPARE(reader->Read(6, 1 << 20).bytes, pages[6].data);  // 3 to 6 kept
    const int passes = reader->GetPassCount();
    QCOMPARE(reader->ReadHead(0, 10).bytes, pages[0].data.left(10));  // the other pass
    QCOMPARE(reader->Read(7, 1 << 20).bytes, pages[7].data);
    QCOMPARE(reader->ReadHead(1, 10).bytes, pages[1].data.left(10));
    QCOMPARE(reader->Read(8, 1 << 20).bytes, pages[8].data);
    QCOMPARE(reader->GetPassCount(), passes + 1);
    QCOMPARE(reader->Read(5, 1 << 20).bytes, pages[5].data);  // kept, not decoded again
    QCOMPARE(reader->GetPassCount(), passes + 1);
}

void TestLibarchiveReader::readHead_openedAgain_keepsThePagesNearTheOneRead()
{
    // Opened again (closed while idle), the heads read from the first page
    // for the double page do not push the pages near the one read before
    // out of the cache: the new reader did not know where that was, and
    // took the head's place for it (M17's review).
    ArchiveDataCache::Instance().SetMaxBytes(4 * 2000);  // 4 pages
    const QList<LibarchiveEntry> pages = Pages(10, 2000);
    const QString path =
        WriteFile(QStringLiteral("pages.7z"), WriteLibarchive(LibarchiveFormat::SevenZip, pages));
    {
        const auto first = OpenFile(path, ArchiveFormat::SevenZip);
        QVERIFY(first);
        QCOMPARE(first->Read(6, 1 << 20).bytes, pages[6].data);  // 3 to 6 kept
    }
    const auto again = OpenFile(path, ArchiveFormat::SevenZip);
    QVERIFY(again);
    QCOMPARE(again->ReadHead(0, 10).bytes, pages[0].data.left(10));
    for (const int position : {3, 4, 5, 6}) {  // a 7z of files: positions as indexes
        QVERIFY2(ArchiveDataCache::Instance().Contains(KeyOf(path), position),
                 qPrintable(QString::number(position)));
    }
}

void TestLibarchiveReader::read_justAfterItsHead_noPassStartsAgain()
{
    // When a page's head does not tell its size (for the double page), the
    // whole page is read next (ImageLoader). That read started again from the
    // beginning in the pass of the page shown, and moved where the archive is
    // read there, pushing the pages near the one shown out (M17's review).
    ArchiveDataCache::Instance().SetMaxBytes(4 * 2000);  // 4 pages
    const QList<LibarchiveEntry> pages = Pages(10, 2000);
    const QString path =
        WriteFile(QStringLiteral("pages.7z"), WriteLibarchive(LibarchiveFormat::SevenZip, pages));
    const auto reader = OpenFile(path, ArchiveFormat::SevenZip);
    QVERIFY(reader);
    QCOMPARE(reader->Read(6, 1 << 20).bytes, pages[6].data);  // shown: 3 to 6 kept
    const int passes = reader->GetPassCount();
    QCOMPARE(reader->ReadHead(0, 10).bytes, pages[0].data.left(10));  // the other pass
    QCOMPARE(reader->Read(0, 1 << 20).bytes, pages[0].data);          // the head did not tell
    QCOMPARE(reader->Read(7, 1 << 20).bytes, pages[7].data);          // on from the one shown
    QCOMPARE(reader->GetPassCount(), passes + 1);                     // the head's only
    for (const int position : {4, 5, 6, 7}) {
        QVERIFY2(ArchiveDataCache::Instance().Contains(KeyOf(path), position),
                 qPrintable(QString::number(position)));
    }
}

void TestLibarchiveReader::releaseDecompressors_read_indexKeptAndAPassStartsAgain()
{
    // docs/milestones/M18.5-memory.md, 工作項目 4: an archive not being read
    // lets go of its decompressor (a 7z's dictionary) after a read; the
    // index stays, and the next read starts a pass again. Listed, it keeps
    // none.
    const QList<LibarchiveEntry> pages = Pages(3, 2000);
    const QString path =
        WriteFile(QStringLiteral("pages.7z"), WriteLibarchive(LibarchiveFormat::SevenZip, pages));
    const auto reader = OpenFile(path, ArchiveFormat::SevenZip);
    QVERIFY(reader);
    QVERIFY(reader->KeepsDecompressors());
    QCOMPARE(reader->GetDecompressorCount(), 0);
    QCOMPARE(reader->Read(0, 1 << 20).bytes, pages[0].data);
    QCOMPARE(reader->GetDecompressorCount(), 1);
    reader->ReleaseDecompressors();
    QCOMPARE(reader->GetDecompressorCount(), 0);
    QCOMPARE(reader->GetEntries().size(), 3);
    const int passes = reader->GetPassCount();
    QCOMPARE(reader->Read(2, 1 << 20).bytes, pages[2].data);
    QCOMPARE(reader->GetPassCount(), passes + 1);
}

void TestLibarchiveReader::releaseIdleDecompressors_passElsewhereUnused_letGo()
{
    // 用完就放 (the owner, 2026-11-27): of the two passes, the one reading
    // elsewhere than the page read last (the double page's sizes) lets go of
    // its decompressor once unused for the time given; the page's stays, and
    // the next page goes on in it.
    ArchiveDataCache::Instance().SetMaxBytes(4 * 2000);  // 4 pages
    const QList<LibarchiveEntry> pages = Pages(10, 2000);
    const QString path =
        WriteFile(QStringLiteral("pages.7z"), WriteLibarchive(LibarchiveFormat::SevenZip, pages));
    const auto reader = OpenFile(path, ArchiveFormat::SevenZip);
    QVERIFY(reader);
    QCOMPARE(reader->Read(6, 1 << 20).bytes, pages[6].data);          // 3 to 6 kept
    QCOMPARE(reader->ReadHead(0, 10).bytes, pages[0].data.left(10));  // the other pass
    QCOMPARE(reader->GetDecompressorCount(), 2);
    reader->ReleaseIdleDecompressors(std::chrono::hours(1));
    QCOMPARE(reader->GetDecompressorCount(), 2);  // both used just now
    reader->ReleaseIdleDecompressors(std::chrono::milliseconds(0));
    QCOMPARE(reader->GetDecompressorCount(), 1);
    const int passes = reader->GetPassCount();
    QCOMPARE(reader->Read(7, 1 << 20).bytes, pages[7].data);
    QCOMPARE(reader->GetPassCount(), passes);  // went on in the page's pass
}

void TestLibarchiveReader::open_sameArchiveAgain_indexFromTheCache()
{
    // Closed while idle and opened again (ArchiveBackend): not listed again.
    const QString path = WriteFile(QStringLiteral("pages.7z"),
                                   WriteLibarchive(LibarchiveFormat::SevenZip, Pages(3, 100)));
    auto first = OpenFile(path, ArchiveFormat::SevenZip);
    QVERIFY(first);
    QCOMPARE(first->GetPassCount(), 1);
    const QStringList names = Names(*first);
    first.reset();
    const auto again = OpenFile(path, ArchiveFormat::SevenZip);
    QVERIFY(again);
    QCOMPARE(again->GetPassCount(), 0);
    QCOMPARE(Names(*again), names);
    QCOMPARE(again->Read(2, 1000).bytes.size(), 100);
}

void TestLibarchiveReader::read_indexSharedWithTheCache_entriesNotCopied()
{
    // The index is shared with ArchiveDataCache: reading must not copy it.
    // A copy made while reading left what the read refers to held by the
    // cache alone, which another thread could drop (M17's review).
    const QString path = WriteFile(QStringLiteral("pages.7z"),
                                   WriteLibarchive(LibarchiveFormat::SevenZip, Pages(3, 100)));
    const auto reader = OpenFile(path, ArchiveFormat::SevenZip);
    QVERIFY(reader);
    // Held here as the cache holds it: a copy made by the reader is another.
    const QList<ArchiveEntry> entries = reader->GetEntries();
    for (const qsizetype index : {2, 0, 1}) {  // the first probes whether it is solid
        QVERIFY(!reader->Read(index, 1000).error);
        QCOMPARE(reader->ReadHead(index, 10).bytes.size(), 10);
    }
    QVERIFY(reader->GetEntries().isSharedWith(entries));
}

void TestLibarchiveReader::open_tarNamesInShiftJis_detected()
{
    // TAR stores bytes: names that are not UTF-8 are detected as ZIP's are.
    const QByteArray volume("\x91\xE6\x82\x50\x8A\xAA");    // 第１巻 in Shift-JIS
    const QByteArray page("\x83\x79\x81\x5B\x83\x57.jpg");  // ページ.jpg
    const auto reader =
        OpenBytes(WriteLibarchive(LibarchiveFormat::Tar,
                                  {LibarchiveEntry{.raw_name = volume + "/", .folder = true},
                                   LibarchiveEntry{.raw_name = volume + "/" + page, .data = "p"}}),
                  ArchiveFormat::Tar);
    QVERIFY(reader);
    QVERIFY(!reader->IsSolid());
    QCOMPARE(reader->GetNameEncoding(), FilenameDecoder::Encoding::ShiftJis);
    QVERIFY2(Names(*reader).contains(QStringLiteral("第１巻/ページ.jpg")),
             qPrintable(Names(*reader).join(u'\n')));
    QCOMPARE(reader->Read(IndexOf(*reader, QStringLiteral("第１巻/ページ.jpg")), 10).bytes,
             QByteArray("p"));
}

void TestLibarchiveReader::open_unicodeNamesInLatin1_asStored()
{
    // Unicode names whose characters are all Latin-1 (pax's, RAR 4's Unicode
    // names) are not bytes to decode: in Windows' C locale libarchive gave
    // é as the byte E9, read as Shift-JIS (M17's review). Names stored as
    // bytes beside them are still detected.
    const auto pax = OpenBytes(
        WriteLibarchive(LibarchiveFormat::TarPax,
                        {LibarchiveEntry{.name = QStringLiteral("Café.jpg"), .data = "1"},
                         LibarchiveEntry{.name = QStringLiteral("表紙.jpg"), .data = "2"},
                         LibarchiveEntry{.name = QStringLiteral("plain.jpg"), .data = "3"}}),
        ArchiveFormat::Tar);
    QVERIFY(pax);
    QCOMPARE(Names(*pax), (QStringList{QStringLiteral("Café.jpg"), QStringLiteral("表紙.jpg"),
                                       QStringLiteral("plain.jpg")}));
    QVERIFY(!pax->HasLegacyNames());
    // 表紙.txt as Shift-JIS bytes, Café.txt with RAR's Unicode name
    // (tests/archives/README.md).
    const auto rar4 = OpenFile(Data(QStringLiteral("rar4-unicode-latin1.rar")), ArchiveFormat::Rar);
    QVERIFY(rar4);
    QCOMPARE(Names(*rar4), (QStringList{QStringLiteral("表紙.txt"), QStringLiteral("Café.txt")}));
    QCOMPARE(rar4->GetNameEncoding(), FilenameDecoder::Encoding::ShiftJis);
    QCOMPARE(rar4->Read(1, 100).bytes, QByteArray("cafe\n"));
}

void TestLibarchiveReader::open_namesAfterAPaxEntry_detected()
{
    // After a pax header libarchive reports pax as the format of every later
    // entry, the ustar ones too, whose names are bytes: as git archive writes
    // them, after its pax global header (docs/milestones/M24-core-fixes.md).
    // Each entry's name as it is: Unicode, or bytes to decode.
    QByteArray pax =
        WriteLibarchive(LibarchiveFormat::TarPax,
                        {LibarchiveEntry{.name = QStringLiteral("Café.jpg"), .data = "1"}});
    // Without the zero blocks that end it, after the entry's data.
    while (pax.endsWith('\0')) {
        pax.chop(1);
    }
    pax.resize((pax.size() + 511) / 512 * 512, '\0');
    const QByteArray page("\x83\x79\x81\x5B\x83\x57.jpg");  // ページ.jpg in Shift-JIS
    const QByteArray ustar = WriteLibarchive(
        LibarchiveFormat::Ustar,
        {LibarchiveEntry{.raw_name = page, .data = "2"},
         LibarchiveEntry{.raw_name = QStringLiteral("表紙.jpg").toUtf8(), .data = "3"}});
    const auto reader = OpenBytes(pax + ustar, ArchiveFormat::Tar);
    QVERIFY(reader);
    QCOMPARE(Names(*reader), (QStringList{QStringLiteral("Café.jpg"), QStringLiteral("ページ.jpg"),
                                          QStringLiteral("表紙.jpg")}));
    QVERIFY(reader->HasLegacyNames());
    QCOMPARE(reader->GetNameEncoding(), FilenameDecoder::Encoding::ShiftJis);
    QCOMPARE(reader->Read(1, 10).bytes, QByteArray("2"));
}

void TestLibarchiveReader::open_decomposedNames_composed()
{
    // Names come composed (NFC) on every system: libarchive decomposes the
    // names it converts on macOS (NFD: が as か and U+3099, M17's review), and
    // archives made on macOS can store them so.
    const QString decomposed = QStringLiteral("が.jpg");
    const QStringList composed{QStringLiteral("が.jpg")};
    const auto seven_zip =
        OpenBytes(WriteLibarchive(LibarchiveFormat::SevenZip,
                                  {LibarchiveEntry{.name = decomposed, .data = "p"}}),
                  ArchiveFormat::SevenZip);
    QVERIFY(seven_zip);
    QCOMPARE(Names(*seven_zip), composed);
    const auto pax = OpenBytes(WriteLibarchive(LibarchiveFormat::TarPax,
                                               {LibarchiveEntry{.name = decomposed, .data = "p"}}),
                               ArchiveFormat::Tar);
    QVERIFY(pax);
    QCOMPARE(Names(*pax), composed);
    const auto bytes =
        OpenBytes(WriteLibarchive(LibarchiveFormat::Tar,
                                  {LibarchiveEntry{.raw_name = decomposed.toUtf8(), .data = "p"}}),
                  ArchiveFormat::Tar);
    QVERIFY(bytes);
    QCOMPARE(Names(*bytes), composed);
}

void TestLibarchiveReader::open_stopRequestedWhileListing_notOpened()
{
    // A compressed TAR is decompressed to be listed: asked to stop between
    // its entries, it ends, not opened, keeping nothing it decompressed
    // (docs/milestones/M24-core-fixes.md, M21-R1).
    QList<LibarchiveEntry> entries;
    for (int i = 0; i < 20; ++i) {
        entries.append(LibarchiveEntry{.raw_name = QByteArray::number(i) + ".jpg",
                                       .data = QByteArray(100, char('a' + i))});
    }
    const QString tar = WriteFile(QStringLiteral("pages.tar.gz"),
                                  WriteLibarchive(LibarchiveFormat::TarGzip, entries));
    ArchiveDataCache::Instance().Clear();
    int asked = 0;
    ListingTurn turn;
    turn.stop = [&asked] {
        return ++asked >= 4;
    };
    VfsError error;
    QVERIFY(!LibarchiveReader::Open(QFileInfo(tar), ArchiveFormat::Tar, {}, &error, turn));
    // Before taking the turn, then before each entry: stopped before the third.
    QCOMPARE(asked, 4);
    QCOMPARE(ArchiveDataCache::Instance().GetBytes(), qint64(0));
    // Not asked to stop: opened.
    const auto reader = LibarchiveReader::Open(QFileInfo(tar), ArchiveFormat::Tar, {}, &error);
    QVERIFY(reader);
    QCOMPARE(reader->GetEntries().size(), 20);
}

void TestLibarchiveReader::hasLegacyNames_tarAnd7z_whetherAnyIsNotUtf8()
{
    // TAR stores bytes, 7z Unicode (docs/milestones/M17-rar-7z.md, 以其他編碼
    // 重新開啟). Kept with the index: an archive opened again knows it too.
    const QByteArray page("\x83\x79\x81\x5B\x83\x57.jpg");  // ページ.jpg in Shift-JIS
    const QString tar = WriteFile(
        QStringLiteral("pages.tar"),
        WriteLibarchive(LibarchiveFormat::Tar, {LibarchiveEntry{.raw_name = page, .data = "p"}}));
    auto first = OpenFile(tar, ArchiveFormat::Tar);
    QVERIFY(first);
    QVERIFY(first->HasLegacyNames());
    first.reset();
    const auto again = OpenFile(tar, ArchiveFormat::Tar);
    QVERIFY(again);
    QCOMPARE(again->GetPassCount(), 0);  // the index from the cache
    QVERIFY(again->HasLegacyNames());
    const auto unicode = OpenBytes(WriteLibarchive(LibarchiveFormat::SevenZip, Pages(1, 10)),
                                   ArchiveFormat::SevenZip);
    QVERIFY(unicode);
    QVERIFY(!unicode->HasLegacyNames());
}

void TestLibarchiveReader::open_compressedTar_isSolidAndReads()
{
    const QList<LibarchiveEntry> pages = Pages(5, 1000);
    const QByteArray bytes = WriteLibarchive(LibarchiveFormat::TarGzip, pages);
    QCOMPARE(SniffArchiveFormat(bytes), ArchiveFormat::Tar);
    const auto reader = OpenBytes(bytes, ArchiveFormat::Tar);
    QVERIFY(reader);
    QVERIFY(reader->IsSolid());  // one stream
    for (const qsizetype index : {4, 1}) {
        QCOMPARE(reader->Read(index, 1 << 20).bytes, pages[index].data);
    }
}

void TestLibarchiveReader::read_tarCompressions_giveThePages_data()
{
    QTest::addColumn<int>("format");  // LibarchiveFormat
    QTest::newRow("gzip") << int(LibarchiveFormat::TarGzip);
    QTest::newRow("bzip2") << int(LibarchiveFormat::TarBzip2);
    QTest::newRow("xz") << int(LibarchiveFormat::TarXz);
    QTest::newRow("lzma") << int(LibarchiveFormat::TarLzma);
    QTest::newRow("zstd") << int(LibarchiveFormat::TarZstd);
}

void TestLibarchiveReader::read_tarCompressions_giveThePages()
{
    // Each compression libarchive is built with gives the pages back (M18.4:
    // zlib, zstd and the others it decompresses with are updated). A page
    // of text too: random bytes, the compressors store mostly as they are.
    QFETCH(int, format);
    QList<LibarchiveEntry> pages = Pages(3, 20'000);
    pages.append(LibarchiveEntry{.name = QStringLiteral("04.jpg"),
                                 .data = QByteArray("page of a comic ").repeated(4000)});
    const QByteArray bytes = WriteLibarchive(LibarchiveFormat(format), pages);
    QCOMPARE(SniffArchiveFormat(bytes), ArchiveFormat::Tar);
    const auto reader = OpenBytes(bytes, ArchiveFormat::Tar);
    QVERIFY(reader);
    QCOMPARE(reader->GetEntries().size(), pages.size());
    for (qsizetype index = 0; index < pages.size(); ++index) {
        const VfsData data = reader->Read(index, 1 << 20);
        QVERIFY2(!data.error, qPrintable(pages[index].name));
        QCOMPARE(data.bytes, pages[index].data);
    }
}

void TestLibarchiveReader::open_compressedTarCutShort_listsWhatIsBefore()
{
    // A compressed TAR (as a solid RAR 5) is decompressed to be listed. Cut
    // short, as an unfinished download, it could not be opened at all (M17's
    // review): the pages before the cut are listed, as in an archive that is
    // not solid, and the one cut is damaged.
    // Pages larger than what libarchive decompresses at a time (64 KiB), so
    // that the first are read before the cut.
    const QList<LibarchiveEntry> pages = Pages(5, 100'000);
    const QByteArray whole = WriteLibarchive(LibarchiveFormat::TarGzip, pages);
    const QString path = WriteFile(QStringLiteral("cut.cbt"), whole.left(whole.size() * 3 / 5));
    VfsError error;
    const auto reader = OpenFile(path, ArchiveFormat::Tar, &error);
    QVERIFY2(reader, qPrintable(error.detail));
    const qsizetype listed = reader->GetEntries().size();
    QVERIFY2(listed >= 2 && listed < 5, qPrintable(QString::number(listed)));
    QCOMPARE(reader->Read(0, 1 << 20).bytes, pages[0].data);
    const VfsData cut = reader->Read(listed - 1, 1 << 20);
    QVERIFY(cut.error);
    QCOMPARE(cut.error->kind, VfsError::Kind::DataCorrupt);
}

void TestLibarchiveReader::open_readFailsWhileListingACompressedTar_failsAndListsAllOnceReadable()
{
    // A read that fails (a disk, a network drive) is not where the file ends:
    // not listed in part, and listed whole once it reads (docs/milestones/
    // M31-bug-fixes.md). Pages larger than a block (64 KiB), not compressed
    // much: it fails within them.
    ArchiveDataCache::Instance().Clear();
    const QList<LibarchiveEntry> pages = Pages(5, 100'000);
    const QString path =
        WriteFile(QStringLiteral("failing.cbt"), WriteLibarchive(LibarchiveFormat::TarGzip, pages));
    LibarchiveReader::FailReadsForTesting(3 * 64 * 1024, 4 * 64 * 1024);
    const auto restore = qScopeGuard([] { LibarchiveReader::FailReadsForTesting(-1, -1); });
    VfsError error;
    QVERIFY(!OpenFile(path, ArchiveFormat::Tar, &error));
    QCOMPARE(error.kind, VfsError::Kind::Other);
    LibarchiveReader::FailReadsForTesting(-1, -1);
    const auto reader = OpenFile(path, ArchiveFormat::Tar, &error);
    QVERIFY2(reader, qPrintable(error.detail));
    QCOMPARE(reader->GetEntries().size(), qsizetype(5));
}

void TestLibarchiveReader::open_readFailsWhileListingARar_failsAndListsAllOnceReadable()
{
    // As a compressed TAR's (above): libarchive's RAR readers tell the end
    // where a read fails (docs/milestones/M33.5-bug-fixes.md). A RAR 4 of
    // stored files, not solid: each header read, then a seek to the next,
    // beyond the first block.
    QList<QPair<QByteArray, QByteArray>> files;
    for (int page = 1; page <= 3; ++page) {
        QByteArray data(100'000, Qt::Uninitialized);
        for (qsizetype i = 0; i < data.size(); ++i) {
            data[i] = char((i * 31 + page * 7) & 0xFF);
        }
        files.append({QByteArray("0") + QByteArray::number(page) + ".jpg", data});
    }
    const QString path = WriteFile(QStringLiteral("failing.cbr"), Rar4(files));
    VfsError error;
    QCOMPARE(OpenFile(path, ArchiveFormat::Rar, &error)->GetEntries().size(), qsizetype(3));
    ArchiveDataCache::Instance().Clear();
    LibarchiveReader::FailReadsForTesting(64 * 1024, 2 * 64 * 1024);
    const auto restore = qScopeGuard([] { LibarchiveReader::FailReadsForTesting(-1, -1); });
    QVERIFY(!OpenFile(path, ArchiveFormat::Rar, &error));
    QCOMPARE(error.kind, VfsError::Kind::Other);
    LibarchiveReader::FailReadsForTesting(-1, -1);
    const auto reader = OpenFile(path, ArchiveFormat::Rar, &error);
    QVERIFY2(reader, qPrintable(error.ToLogString()));
    QCOMPARE(reader->GetEntries().size(), qsizetype(3));
}

void TestLibarchiveReader::read_readFailsInASolidArchive_isTriedAgain()
{
    // A page whose read failed is not damaged: read again, it is read
    // (docs/milestones/M31-bug-fixes.md). It fails in the 7z's data; its
    // header, at the end, reads.
    ArchiveDataCache::Instance().Clear();
    const QList<LibarchiveEntry> pages = Pages(3, 100'000);
    const QString path = WriteFile(QStringLiteral("failing.cb7"),
                                   WriteLibarchive(LibarchiveFormat::SevenZip, pages));
    VfsError error;
    const auto reader = OpenFile(path, ArchiveFormat::SevenZip, &error);
    QVERIFY2(reader, qPrintable(error.detail));
    LibarchiveReader::FailReadsForTesting(64 * 1024, 2 * 64 * 1024);
    const auto restore = qScopeGuard([] { LibarchiveReader::FailReadsForTesting(-1, -1); });
    const VfsData failed = reader->Read(0, 1 << 20);
    QVERIFY(failed.error);
    QCOMPARE(failed.error->kind, VfsError::Kind::Other);
    LibarchiveReader::FailReadsForTesting(-1, -1);
    const VfsData again = reader->Read(0, 1 << 20);
    QVERIFY2(!again.error, again.error ? qPrintable(again.error->ToLogString()) : "");
    QCOMPARE(again.bytes, pages[0].data);
}

void TestLibarchiveReader::read_readFailsWithinACompressedRar5Page_isTriedAgain()
{
    // A read that fails within a page's compressed data: libarchive's RAR 5
    // reader tells the end of the data there, as if the page were damaged
    // (docs/milestones/M33.5-bug-fixes.md). test1.bin's 356 bytes start at
    // 68: the reads fail from 100 on.
    VfsError error;
    const auto reader =
        OpenFile(Data(QStringLiteral("libarchive/test_read_format_rar5_multiple_files.rar")),
                 ArchiveFormat::Rar, &error);
    QVERIFY2(reader, qPrintable(error.ToLogString()));
    const qsizetype index = IndexOf(*reader, QStringLiteral("test1.bin"));
    QVERIFY(index >= 0);
    LibarchiveReader::FailReadsForTesting(100, 1 << 20);
    const auto restore = qScopeGuard([] { LibarchiveReader::FailReadsForTesting(-1, -1); });
    const VfsData failed = reader->Read(index, 1 << 20);
    QVERIFY(failed.error);
    QVERIFY2(failed.error->kind == VfsError::Kind::Other, qPrintable(failed.error->ToLogString()));
    LibarchiveReader::FailReadsForTesting(-1, -1);
    const VfsData again = reader->Read(index, 1 << 20);
    QVERIFY2(!again.error, again.error ? qPrintable(again.error->ToLogString()) : "");
    QCOMPARE(again.bytes.size(), qsizetype(4096));
}

void TestLibarchiveReader::read_largerThanTheLimit_isTooLarge()
{
    const auto reader = OpenBytes(WriteLibarchive(LibarchiveFormat::SevenZip, Pages(2, 5000)),
                                  ArchiveFormat::SevenZip);
    QVERIFY(reader);
    const VfsData data = reader->Read(1, 4999);
    QVERIFY(data.error);
    QCOMPARE(data.error->kind, VfsError::Kind::TooLarge);
    QCOMPARE(data.error->path.inner, QStringLiteral("02.jpg"));
}

void TestLibarchiveReader::open_namesBeyondTheLimit_isTooLarge()
{
    // A compressed TAR's names are not limited by its size: more than
    // kMaxNamesSize bytes of them are refused, as too many entries are
    // (docs/milestones/M22-critical-fixes.md).
    constexpr qsizetype kNameLength = 500'000;
    QList<LibarchiveEntry> entries;
    for (qsizetype size = 0; size <= LibarchiveReader::kMaxNamesSize; size += kNameLength) {
        entries << LibarchiveEntry{
            .name = QString(kNameLength - 8, u'x') +
                    QStringLiteral("%1.jpg").arg(entries.size(), 4, 10, QLatin1Char('0')),
            .data = "1"};
    }
    const QByteArray bytes = WriteLibarchive(LibarchiveFormat::TarGzip, entries);
    VfsError error;
    QVERIFY(!OpenBytes(bytes, ArchiveFormat::Tar, &error));
    QCOMPARE(error.kind, VfsError::Kind::TooLarge);
}

void TestLibarchiveReader::readHead_entry_givesTheStart()
{
    const QList<LibarchiveEntry> pages = Pages(3, 3000);
    for (const LibarchiveFormat format : {LibarchiveFormat::SevenZip, LibarchiveFormat::Tar}) {
        const auto reader = OpenBytes(
            WriteLibarchive(format, pages),
            format == LibarchiveFormat::Tar ? ArchiveFormat::Tar : ArchiveFormat::SevenZip);
        QVERIFY(reader);
        QCOMPARE(reader->ReadHead(2, 100).bytes, pages[2].data.left(100));
        QCOMPARE(reader->ReadHead(0, 10'000).bytes, pages[0].data);  // all of a shorter one
        QCOMPARE(reader->Read(1, 1 << 20).bytes, pages[1].data);     // reading goes on
    }
}

void TestLibarchiveReader::read_folder_isNotAFile()
{
    const auto reader =
        OpenFile(Data(QStringLiteral("libarchive/test_read_format_rar.rar")), ArchiveFormat::Rar);
    QVERIFY(reader);
    const VfsData data = reader->Read(IndexOf(*reader, QStringLiteral("testdir")), 1000);
    QVERIFY(data.error);
    QCOMPARE(data.error->kind, VfsError::Kind::NotAFile);
}

}  // namespace tsuzuku

QTEST_GUILESS_MAIN(tsuzuku::TestLibarchiveReader)
#include "test_LibarchiveReader.moc"
