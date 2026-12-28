#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QScopeGuard>
#include <QSemaphore>
#include <QSet>
#include <QTemporaryDir>
#include <QTest>

#include <atomic>
#include <thread>

#include "../archive/LibarchiveWriter.h"
#include "../archive/ZipWriter.h"
#include "archive/ArchiveDataCache.h"
#include "vfs/ArchiveBackend.h"

namespace tsuzuku {

using test::LibarchiveEntry;
using test::LibarchiveFormat;
using test::WriteLibarchive;
using test::WriteZip;
using test::ZipEntry;

namespace {

const QDateTime kDate(QDate(2023, 4, 5), QTime(6, 7, 8));

// "表紙.jpg" in Shift-JIS, and a name that is not Shift-JIS at all.
const QByteArray kShiftJisCover("\x95\x5C\x8E\x86\x2E\x6A\x70\x67");
const QByteArray kBrokenName("\x81 bad.jpg");

bool WriteFile(const QString& path, const QByteArray& bytes)
{
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size();
}

// The start of a solid RAR 4 archive: the signature, and the main header with
// the solid flag (0x0008). libarchive cannot read them, so they are not
// supported (docs/milestones/M17-rar-7z.md, 待確認問題 8).
QByteArray SolidRar4()
{
    return QByteArray("Rar!\x1A\x07\x00", 7) + QByteArray::fromHex("00007308000d00000000000000");
}

QStringList NamesOf(const QList<VfsNode>& nodes)
{
    QStringList names;
    for (const VfsNode& node : nodes) {
        names << node.name;
    }
    names.sort();
    return names;
}

const VfsNode* Find(const QList<VfsNode>& nodes, const QString& name)
{
    for (const VfsNode& node : nodes) {
        if (node.name == name) {
            return &node;
        }
    }
    return nullptr;
}

}  // namespace

// Archives as folders (docs/milestones/M9-zip-cbz.md, 工作項目 3), with
// archives made by tests/archive/ZipWriter.h in a temporary folder.
class TestArchiveBackend : public QObject {
    Q_OBJECT

private slots:
    void init();
    void cleanup();
    void list_root_givesFoldersAndFiles();
    void list_folder_givesItsItems();
    void list_folderEntries_haveTheirDates();
    void list_messyPaths_areCleaned();
    void list_driveLettersOneAfterAnother_allCleaned();
    void list_entryWhoseNameCannotBeRead_listedAndMarked();
    void list_hiddenAndMacFiles_areLeftOut();
    void list_samePathTwice_numbersTheSecond();
    void list_samePathTwiceWithPercentInTheName_numbersTheSecond();
    void list_manyEntriesOfOneName_numbersEachOnce();
    void list_entryBeyondTheLimits_isLeftOut();
    void list_foldersBeyondTheLimit_leftOutWithTheirEntries();
    void list_fileThenFolderOfOnePath_numbersTheFolder();
    void list_undecodableName_keepsTheBytes();
    void list_undecodableNamesOfManySeparators_listedAtOnce();
    void list_undecodableFolder_keepsTheBytesOfItsName();
    void list_undecodableRar4Folder_keepsTheBytesOfItsName();
    void list_missingFolder_isNotFound();
    void list_file_isNotAFolder();
    void list_brokenArchive_givesTheReason_data();
    void list_brokenArchive_givesTheReason();
    void read_file_givesTheContent();
    void read_missingOrFolder_givesTheReason();
    void read_failure_hasThePathAskedFor();
    void readHead_file_givesTheStart();
    void readHead_failure_givesTheReasonAndThePathAskedFor();
    void open_sameArchive_staysOpenOnce();
    void open_moreThanTheMaximum_closesTheOldest();
    void open_changedArchive_isOpenedAgain();
    void closeIdle_closesTheArchives();
    void closeUnder_folderOfAnOpenArchive_closesOnlyThose();
    void holdOff_folderOfAnArchive_cannotOpenItUntilTheHoldEnds();
    void holdOff_archiveBeingOpened_isStoppedAndClosed();
    void holdOff_archiveReadOutOfTheOpenOnes_waitedFor();
    void listNames_stopRequested_endsEarlyAndKeepsNothing();
    void closeIdle_solidArchiveReadPartOfTheWay_staysOpenLonger();
    void setReading_anotherArchive_theOneBeforeLetsGoOfItsDecompressor();
    void read_archiveNotBeingRead_letsGoOfItsDecompressorWhenDone();
    void read_archivesNotBeingReadOnTwoThreads_oneAtATime();
    void list_archivesNotBeingReadOnTwoThreads_oneAtATime();
    void setReading_anotherArchive_theOneBeforeLetsGoOfWhatItDecompressed();
    void read_archiveNotBeingRead_keepsNothingDecompressed();
    void list_compressedTarNotBeingRead_keepsNothingDecompressed();
    void closeIdle_archiveBeingRead_letsGoOfTheUnusedPass();
    void setOptions_decodesTheNamesAgain();
    void setNameEncoding_oneArchive_listsItsNamesInThatEncoding();
    void getNameEncoding_opened_knowsTheEncodingsAndWhetherOneIsNeeded();
    void setOptions_changed_automaticEncodingUnknownUntilOpened();
    void open_archiveKeptOpen_canBeDeleted();
    void read_fromTwoThreads_givesTheContent();

private:
    QString Write(const QString& name, const QList<ZipEntry>& entries);

    std::unique_ptr<QTemporaryDir> folder_;
};

void TestArchiveBackend::init()
{
    folder_ = std::make_unique<QTemporaryDir>();
    QVERIFY(folder_->isValid());
}

void TestArchiveBackend::cleanup()
{
    // The solid archives' cache is the program's: back to its default size,
    // without what the tests' archives left in it.
    ArchiveDataCache::Instance().Clear();
    ArchiveDataCache::Instance().SetMaxBytes(ArchiveDataCache::kDefaultMaxBytes);
}

QString TestArchiveBackend::Write(const QString& name, const QList<ZipEntry>& entries)
{
    const QString path = folder_->filePath(name);
    if (!WriteFile(path, WriteZip(entries))) {
        qWarning() << "Cannot write" << path;
    }
    return path;
}

void TestArchiveBackend::list_root_givesFoldersAndFiles()
{
    const QString zip = Write(QStringLiteral("第01卷.zip"),
                              {
                                  ZipEntry{.name = "第1話/001.jpg", .data = "1"},
                                  ZipEntry{.name = "第1話/002.jpg", .data = "2"},
                                  ZipEntry{.name = "cover.jpg", .data = "cover", .modified = kDate},
                                  ZipEntry{.name = "readme.txt", .data = "text"},
                                  ZipEntry{.name = "extra.zip", .data = "zip"},
                              });
    ArchiveBackend backend;
    const VfsListing listing = backend.List(VfsPath{zip, QString()});
    QVERIFY(!listing.error);
    QCOMPARE(NamesOf(listing.nodes),
             QStringList({"cover.jpg", "extra.zip", "readme.txt", "第1話"}));

    const VfsNode* folder = Find(listing.nodes, QStringLiteral("第1話"));
    QCOMPARE(folder->kind, NodeKind::Folder);
    QCOMPARE(folder->path, (VfsPath{zip, QStringLiteral("第1話")}));
    const VfsNode* cover = Find(listing.nodes, QStringLiteral("cover.jpg"));
    QCOMPARE(cover->kind, NodeKind::Image);
    QCOMPARE(cover->path, (VfsPath{zip, QStringLiteral("cover.jpg")}));
    QCOMPARE(cover->size, qint64(5));
    QCOMPARE(cover->modified, kDate.toUTC());
    QCOMPARE(Find(listing.nodes, QStringLiteral("readme.txt"))->kind, NodeKind::Other);
    // Archives in archives are not entered.
    QCOMPARE(Find(listing.nodes, QStringLiteral("extra.zip"))->kind, NodeKind::Other);
}

void TestArchiveBackend::list_folder_givesItsItems()
{
    const QString zip =
        Write(QStringLiteral("a.zip"), {
                                           ZipEntry{.name = "第1話/001.jpg", .data = "1"},
                                           ZipEntry{.name = "第1話/sub/002.jpg", .data = "2"},
                                       });
    ArchiveBackend backend;
    const VfsListing listing = backend.List(VfsPath{zip, QStringLiteral("第1話")});
    QVERIFY(!listing.error);
    QCOMPARE(NamesOf(listing.nodes), QStringList({"001.jpg", "sub"}));
    QCOMPARE(Find(listing.nodes, QStringLiteral("001.jpg"))->path,
             (VfsPath{zip, QStringLiteral("第1話/001.jpg")}));
    const VfsListing sub = backend.List(VfsPath{zip, QStringLiteral("第1話/sub")});
    QCOMPARE(NamesOf(sub.nodes), QStringList({"002.jpg"}));
}

void TestArchiveBackend::list_folderEntries_haveTheirDates()
{
    // A folder with an entry of its own has its date; one made from a
    // file's path has the archive's.
    const QString zip =
        Write(QStringLiteral("a.zip"), {
                                           ZipEntry{.name = "dated/", .modified = kDate},
                                           ZipEntry{.name = "implied/1.jpg", .data = "1"},
                                       });
    ArchiveBackend backend;
    const VfsListing listing = backend.List(VfsPath{zip, QString()});
    QCOMPARE(NamesOf(listing.nodes), QStringList({"dated", "implied"}));
    QCOMPARE(Find(listing.nodes, QStringLiteral("dated"))->modified, kDate.toUTC());
    QCOMPARE(Find(listing.nodes, QStringLiteral("implied"))->modified,
             QFileInfo(zip).lastModified(QTimeZone::UTC));
}

void TestArchiveBackend::list_messyPaths_areCleaned()
{
    const QString zip =
        Write(QStringLiteral("a.zip"), {
                                           ZipEntry{.name = "\\back\\1.jpg", .data = "1"},
                                           ZipEntry{.name = "/abs/2.jpg", .data = "2"},
                                           ZipEntry{.name = "./dot/../3.jpg", .data = "3"},
                                           ZipEntry{.name = "C:/drive/4.jpg", .data = "4"},
                                       });
    ArchiveBackend backend;
    QCOMPARE(NamesOf(backend.List(VfsPath{zip, QString()}).nodes),
             QStringList({"abs", "back", "dot", "drive"}));
    QCOMPARE(NamesOf(backend.List(VfsPath{zip, QStringLiteral("back")}).nodes),
             QStringList({"1.jpg"}));
    QCOMPARE(backend.Read(VfsPath{zip, QStringLiteral("dot/3.jpg")}, 100).bytes, QByteArray("3"));
    QCOMPARE(backend.Read(VfsPath{zip, QStringLiteral("drive/4.jpg")}, 100).bytes, QByteArray("4"));
}

void TestArchiveBackend::list_driveLettersOneAfterAnother_allCleaned()
{
    // A name with a drive letter after another (made so): both go, as the
    // first does, not a folder "D:" that lists the root again (M31.5,
    // VFS-07: listing and reading cleaned its path once more).
    const QString zip =
        Write(QStringLiteral("a.zip"), {
                                           ZipEntry{.name = "C:/D:/1.jpg", .data = "1"},
                                           ZipEntry{.name = "2.jpg", .data = "2"},
                                       });
    ArchiveBackend backend;
    QCOMPARE(NamesOf(backend.List(VfsPath{zip, QString()}).nodes), QStringList({"1.jpg", "2.jpg"}));
    QCOMPARE(backend.Read(VfsPath{zip, QStringLiteral("1.jpg")}, 100).bytes, QByteArray("1"));
}

void TestArchiveBackend::list_entryWhoseNameCannotBeRead_listedAndMarked()
{
    // Its name could not be read at all (M31.5, ARC-06): listed by its place,
    // marked for the error list, and read as the others.
    const QString rar =
        QStringLiteral(TSUZUKU_SOURCE_DIR "/tests/archives/rar4-unreadable-name.rar");
    ArchiveBackend backend;
    const VfsListing listing = backend.List(VfsPath{rar, QString()});
    QVERIFY(!listing.error);
    QCOMPARE(NamesOf(listing.nodes), QStringList({"001.txt", "\uFFFD 2"}));
    const VfsNode* node = Find(listing.nodes, QStringLiteral("\uFFFD 2"));
    QVERIFY(node);
    QVERIFY(node->name_unreadable);
    QVERIFY(!Find(listing.nodes, QStringLiteral("001.txt"))->name_unreadable);
    QCOMPARE(backend.Read(node->path, 100).bytes, QByteArray("page 2"));
}

void TestArchiveBackend::list_hiddenAndMacFiles_areLeftOut()
{
    const QString zip =
        Write(QStringLiteral("a.zip"), {
                                           ZipEntry{.name = "__MACOSX/._1.jpg", .data = "x"},
                                           ZipEntry{.name = "._1.jpg", .data = "x"},
                                           ZipEntry{.name = ".DS_Store", .data = "x"},
                                           ZipEntry{.name = "Thumbs.db", .data = "x"},
                                           ZipEntry{.name = "desktop.ini", .data = "x"},
                                           ZipEntry{.name = ".hidden/2.jpg", .data = "x"},
                                           ZipEntry{.name = "1.jpg", .data = "1"},
                                       });
    ArchiveBackend backend;
    QCOMPARE(NamesOf(backend.List(VfsPath{zip, QString()}).nodes), QStringList({"1.jpg"}));
}

void TestArchiveBackend::list_samePathTwice_numbersTheSecond()
{
    const QString zip =
        Write(QStringLiteral("a.zip"), {
                                           ZipEntry{.name = "1.jpg", .data = "first"},
                                           ZipEntry{.name = "1.jpg", .data = "second"},
                                       });
    ArchiveBackend backend;
    QCOMPARE(NamesOf(backend.List(VfsPath{zip, QString()}).nodes),
             QStringList({"1 (2).jpg", "1.jpg"}));
    QCOMPARE(backend.Read(VfsPath{zip, QStringLiteral("1.jpg")}, 100).bytes, QByteArray("first"));
    QCOMPARE(backend.Read(VfsPath{zip, QStringLiteral("1 (2).jpg")}, 100).bytes,
             QByteArray("second"));
}

void TestArchiveBackend::list_samePathTwiceWithPercentInTheName_numbersTheSecond()
{
    // The name as it is, %1 and all, and then the number
    // (docs/milestones/M24-core-fixes.md).
    const QString zip =
        Write(QStringLiteral("a.zip"), {
                                           ZipEntry{.name = "a%1b.jpg", .data = "first"},
                                           ZipEntry{.name = "a%1b.jpg", .data = "second"},
                                       });
    ArchiveBackend backend;
    QCOMPARE(NamesOf(backend.List(VfsPath{zip, QString()}).nodes),
             QStringList({"a%1b (2).jpg", "a%1b.jpg"}));
    QCOMPARE(backend.Read(VfsPath{zip, QStringLiteral("a%1b (2).jpg")}, 100).bytes,
             QByteArray("second"));
}

void TestArchiveBackend::list_manyEntriesOfOneName_numbersEachOnce()
{
    // A crafted archive can have up to 100,000 entries of one name. Counting
    // from 2 for each would take minutes; the numbers go on instead, past
    // the names taken by other entries.
    QList<ZipEntry> entries{ZipEntry{.name = "1 (3).jpg", .data = "three"}};
    constexpr int kCount = 30000;
    for (int i = 0; i < kCount; ++i) {
        entries << ZipEntry{.name = "1.jpg", .data = "1"};
    }
    const QString zip = Write(QStringLiteral("a.zip"), entries);
    ArchiveBackend backend;
    const VfsListing listing = backend.List(VfsPath{zip, QString()});
    QVERIFY(!listing.error);
    QCOMPARE(listing.nodes.size(), kCount + 1);
    QSet<QString> names;
    for (const VfsNode& node : listing.nodes) {
        names.insert(node.name);
    }
    QCOMPARE(names.size(), kCount + 1);
    QVERIFY(names.contains(QStringLiteral("1 (2).jpg")));
    QVERIFY(names.contains(QStringLiteral("1 (4).jpg")));  // past 1 (3).jpg
    QVERIFY(names.contains(QStringLiteral("1 (%1).jpg").arg(kCount + 1)));
    QCOMPARE(backend.Read(VfsPath{zip, QStringLiteral("1 (3).jpg")}, 100).bytes,
             QByteArray("three"));
}

void TestArchiveBackend::list_entryBeyondTheLimits_isLeftOut()
{
    // docs/milestones/M22-critical-fixes.md: a name longer than
    // kMaxNameLength, or a path of more parts than kMaxPathParts, is left
    // out; the others stay.
    const auto deep = [](const QByteArray& first, qsizetype parts) {
        QByteArray name = first;
        for (qsizetype i = 2; i < parts; ++i) {
            name += "/a";
        }
        return name + "/1.jpg";
    };
    const auto long_name = [](const QByteArray& folder, qsizetype length) {
        return folder + '/' + QByteArray(length - folder.size() - 1 - 4, 'x') + ".jpg";
    };
    const QByteArray deepest = deep("deep", ArchiveBackend::kMaxPathParts);
    const QByteArray longest = long_name("long", ArchiveBackend::kMaxNameLength);
    const QString zip = Write(
        QStringLiteral("a.zip"),
        {
            ZipEntry{.name = "ok/1.jpg", .data = "1"},
            ZipEntry{.name = deepest, .data = "2"},
            ZipEntry{.name = deep("deeper", ArchiveBackend::kMaxPathParts + 1), .data = "3"},
            ZipEntry{.name = longest, .data = "4"},
            ZipEntry{.name = long_name("longer", ArchiveBackend::kMaxNameLength + 1), .data = "5"},
        });
    ArchiveBackend backend;
    const VfsListing root = backend.List(VfsPath{zip, QString()});
    QVERIFY(!root.error);
    QCOMPARE(NamesOf(root.nodes),
             (QStringList{QStringLiteral("deep"), QStringLiteral("long"), QStringLiteral("ok")}));
    QCOMPARE(backend.Read(VfsPath{zip, QString::fromLatin1(deepest)}, 10).bytes, QByteArray("2"));
    QCOMPARE(backend.Read(VfsPath{zip, QString::fromLatin1(longest)}, 10).bytes, QByteArray("4"));
}

void TestArchiveBackend::list_foldersBeyondTheLimit_leftOutWithTheirEntries()
{
    // Folders whose paths come to more than kMaxFoldersSize: the entries
    // needing more are left out, those before stay whole. Each entry here
    // makes 127 folders, of about 2,000 characters each.
    constexpr int kCount = 100;
    const QByteArray part(30, 'x');
    QList<ZipEntry> entries;
    for (int i = 0; i < kCount; ++i) {
        QByteArray name = QByteArray::number(1000 + i);
        for (qsizetype parts = 2; parts < ArchiveBackend::kMaxPathParts; ++parts) {
            name += '/' + part;
        }
        entries << ZipEntry{.name = name + "/1.jpg", .data = QByteArray::number(i)};
    }
    const QString zip = Write(QStringLiteral("a.zip"), entries);
    ArchiveBackend backend;
    const VfsListing root = backend.List(VfsPath{zip, QString()});
    QVERIFY(!root.error);
    QVERIFY2(root.nodes.size() < kCount, qPrintable(QString::number(root.nodes.size())));
    QVERIFY(Find(root.nodes, QStringLiteral("1000")));
    QVERIFY(!Find(root.nodes, QStringLiteral("1099")));
    QCOMPARE(backend.Read(VfsPath{zip, QString::fromLatin1(entries.first().name)}, 10).bytes,
             QByteArray("0"));
}

void TestArchiveBackend::list_fileThenFolderOfOnePath_numbersTheFolder()
{
    // A file named "a", then files in a folder "a": two items, the folder
    // numbered, and the files after it in that folder too.
    const QString zip = Write(QStringLiteral("a.zip"), {
                                                           ZipEntry{.name = "a", .data = "file"},
                                                           ZipEntry{.name = "a/1.jpg", .data = "1"},
                                                           ZipEntry{.name = "a/"},
                                                           ZipEntry{.name = "a/2.jpg", .data = "2"},
                                                       });
    ArchiveBackend backend;
    const VfsListing listing = backend.List(VfsPath{zip, QString()});
    QCOMPARE(NamesOf(listing.nodes), QStringList({"a", "a (2)"}));
    QCOMPARE(Find(listing.nodes, QStringLiteral("a"))->kind, NodeKind::Other);
    const VfsNode* folder = Find(listing.nodes, QStringLiteral("a (2)"));
    QCOMPARE(folder->kind, NodeKind::Folder);
    QCOMPARE(folder->path, (VfsPath{zip, QStringLiteral("a (2)")}));
    QCOMPARE(NamesOf(backend.List(folder->path).nodes), QStringList({"1.jpg", "2.jpg"}));
    QCOMPARE(backend.Read(VfsPath{zip, QStringLiteral("a")}, 100).bytes, QByteArray("file"));
    QCOMPARE(backend.Read(VfsPath{zip, QStringLiteral("a (2)/2.jpg")}, 100).bytes, QByteArray("2"));
}

void TestArchiveBackend::list_undecodableName_keepsTheBytes()
{
    const QString zip =
        Write(QStringLiteral("a.zip"), {
                                           ZipEntry{.name = kShiftJisCover, .data = "1"},
                                           ZipEntry{.name = kBrokenName, .data = "2"},
                                       });
    ArchiveBackend backend;
    const VfsListing listing = backend.List(VfsPath{zip, QString()});
    const VfsNode* cover = Find(listing.nodes, QStringLiteral("表紙.jpg"));
    QVERIFY(cover);
    QVERIFY(cover->undecoded_name.isEmpty());
    const VfsNode* broken =
        Find(listing.nodes, QString(QChar::ReplacementCharacter) + QStringLiteral(" bad.jpg"));
    QVERIFY(broken);
    QCOMPARE(broken->undecoded_name, kBrokenName);
    QCOMPARE(broken->name_encoding, QStringLiteral("Shift-JIS"));
    QCOMPARE(backend.Read(broken->path, 100).bytes, QByteArray("2"));
}

void TestArchiveBackend::list_undecodableNamesOfManySeparators_listedAtOnce()
{
    // The bytes of the parts of names that cannot be decoded completely are
    // found in a time of a name's length, whatever its separators
    // (docs/milestones/M22-critical-fixes.md): about that of names as long
    // without them, which decoding them takes. Many times longer before.
    constexpr int kCount = 60;
    const auto list = [this](char filler, qint64* ms) {
        QList<ZipEntry> entries{ZipEntry{.name = kShiftJisCover, .data = "cover"}};
        for (int i = 0; i < kCount; ++i) {
            entries << ZipEntry{
                .name = QByteArray(4000, filler) + "a/\x81" + QByteArray::number(i) + ".jpg",
                .data = "1"};
        }
        const QString zip = Write(QStringLiteral("%1.zip").arg(int(filler)), entries);
        ArchiveBackend backend;
        QElapsedTimer timer;
        timer.start();
        const QString folder =
            (filler == '/' ? QString() : QString(4000, QLatin1Char(filler))) + QStringLiteral("a");
        VfsListing listing = backend.List(VfsPath{zip, folder});
        *ms = timer.elapsed();
        return listing;
    };
    qint64 without_ms = 0;
    const VfsListing without = list('x', &without_ms);
    qint64 with_ms = 0;
    const VfsListing with = list('/', &with_ms);
    QVERIFY2(
        with_ms < 4 * without_ms + 2000,
        qPrintable(
            QStringLiteral("%1 ms; %2 ms without the separators").arg(with_ms).arg(without_ms)));
    QCOMPARE(without.nodes.size(), kCount);
    QCOMPARE(with.nodes.size(), kCount);
    const VfsNode* first =
        Find(with.nodes, QString(QChar::ReplacementCharacter) + QStringLiteral("0.jpg"));
    QVERIFY(first);
    QCOMPARE(first->undecoded_name, QByteArray("\x81"
                                               "0.jpg"));  // its own bytes
}

void TestArchiveBackend::list_undecodableRar4Folder_keepsTheBytesOfItsName()
{
    // RAR 4's separators are '\' as stored, '/' once decoded: the folder's
    // own bytes, not those of the whole path (M17's review;
    // tests/archives/README.md).
    QTemporaryDir folder;
    const QString rar = folder.filePath(QStringLiteral("a.rar"));
    QVERIFY(QFile::copy(
        QStringLiteral(TSUZUKU_SOURCE_DIR "/tests/archives/rar4-undecodable-folder.rar"), rar));
    ArchiveBackend backend;
    const VfsListing root = backend.List(VfsPath{rar, QString()});
    QCOMPARE(root.nodes.size(), 1);
    QCOMPARE(root.nodes.first().kind, NodeKind::Folder);
    QCOMPARE(root.nodes.first().undecoded_name, QByteArray("\x81\x20", 2));
}

void TestArchiveBackend::list_undecodableFolder_keepsTheBytesOfItsName()
{
    // Each item keeps the bytes of its own name: a folder made from a file's
    // path, the file in it (whose name decodes: none), and a file of a
    // folder that decodes. The second byte of 表 is '\': not a separator.
    const QByteArray folder("\x81 bad");
    const QString zip = Write(QStringLiteral("a.zip"),
                              {
                                  ZipEntry{.name = folder + '/' + kShiftJisCover, .data = "1"},
                                  ZipEntry{.name = "ok/" + kBrokenName, .data = "2"},
                              });
    ArchiveBackend backend;
    const VfsListing root = backend.List(VfsPath{zip, QString()});
    const QString folder_name = QString(QChar::ReplacementCharacter) + QStringLiteral(" bad");
    const VfsNode* broken = Find(root.nodes, folder_name);
    QVERIFY(broken);
    QCOMPARE(broken->undecoded_name, folder);
    QCOMPARE(broken->name_encoding, QStringLiteral("Shift-JIS"));
    QVERIFY(Find(root.nodes, QStringLiteral("ok"))->undecoded_name.isEmpty());

    const VfsListing in_broken = backend.List(broken->path);
    QCOMPARE(NamesOf(in_broken.nodes), QStringList({"表紙.jpg"}));
    QVERIFY(in_broken.nodes.first().undecoded_name.isEmpty());
    const VfsListing in_ok = backend.List(VfsPath{zip, QStringLiteral("ok")});
    QCOMPARE(in_ok.nodes.size(), 1);
    QCOMPARE(in_ok.nodes.first().undecoded_name, kBrokenName);
}

void TestArchiveBackend::list_missingFolder_isNotFound()
{
    const QString zip = Write(QStringLiteral("a.zip"), {ZipEntry{.name = "1.jpg", .data = "1"}});
    ArchiveBackend backend;
    const VfsPath missing{zip, QStringLiteral("missing")};
    const VfsListing listing = backend.List(missing);
    QVERIFY(listing.error);
    QCOMPARE(listing.error->kind, VfsError::Kind::NotFound);
    QCOMPARE(listing.error->path, missing);
}

void TestArchiveBackend::list_file_isNotAFolder()
{
    const QString zip = Write(QStringLiteral("a.zip"), {ZipEntry{.name = "1.jpg", .data = "1"}});
    ArchiveBackend backend;
    const VfsListing listing = backend.List(VfsPath{zip, QStringLiteral("1.jpg")});
    QVERIFY(listing.error);
    QCOMPARE(listing.error->kind, VfsError::Kind::NotAFolder);
}

void TestArchiveBackend::list_brokenArchive_givesTheReason_data()
{
    QTest::addColumn<QByteArray>("bytes");
    QTest::addColumn<VfsError::Kind>("kind");
    QTest::newRow("corrupt") << QByteArray("not an archive").repeated(20)
                             << VfsError::Kind::Corrupt;
    QTest::newRow("damaged rar") << QByteArray("Rar!\x1A\x07\x01\x00 data", 13)
                                 << VfsError::Kind::Corrupt;
    QTest::newRow("solid rar 4") << SolidRar4() << VfsError::Kind::Unsupported;
}

void TestArchiveBackend::list_brokenArchive_givesTheReason()
{
    QFETCH(QByteArray, bytes);
    QFETCH(VfsError::Kind, kind);
    const QString path = folder_->filePath(QStringLiteral("a.cbz"));
    QVERIFY(WriteFile(path, bytes));
    ArchiveBackend backend;
    const VfsPath container{path, QString()};
    const VfsListing listing = backend.List(container);
    QVERIFY(listing.error);
    QCOMPARE(listing.error->kind, kind);
    QCOMPARE(listing.error->path, container);
    QCOMPARE(backend.GetOpenCount(), 0);
}

void TestArchiveBackend::read_file_givesTheContent()
{
    const QString zip = Write(QStringLiteral("a.zip"),
                              {ZipEntry{.name = "第1話/001.jpg", .data = "page", .method = 8}});
    ArchiveBackend backend;
    const VfsData data = backend.Read(VfsPath{zip, QStringLiteral("第1話/001.jpg")}, 100);
    QVERIFY(!data.error);
    QCOMPARE(data.bytes, QByteArray("page"));
}

void TestArchiveBackend::read_missingOrFolder_givesTheReason()
{
    const QString zip = Write(QStringLiteral("a.zip"), {ZipEntry{.name = "a/1.jpg", .data = "1"}});
    ArchiveBackend backend;
    VfsData data = backend.Read(VfsPath{zip, QStringLiteral("missing.jpg")}, 100);
    QVERIFY(data.error);
    QCOMPARE(data.error->kind, VfsError::Kind::NotFound);
    data = backend.Read(VfsPath{zip, QStringLiteral("a")}, 100);
    QVERIFY(data.error);
    QCOMPARE(data.error->kind, VfsError::Kind::NotAFile);
    data = backend.Read(
        VfsPath{folder_->filePath(QStringLiteral("missing.zip")), QStringLiteral("1.jpg")}, 100);
    QVERIFY(data.error);
    QCOMPARE(data.error->kind, VfsError::Kind::NotFound);
}

void TestArchiveBackend::read_failure_hasThePathAskedFor()
{
    const QString zip = Write(QStringLiteral("a.zip"),
                              {ZipEntry{.name = "a\\1.jpg", .data = "1", .encrypted = true}});
    ArchiveBackend backend;
    const VfsPath path{zip, QStringLiteral("a/1.jpg")};
    const VfsData data = backend.Read(path, 100);
    QVERIFY(data.error);
    QCOMPARE(data.error->kind, VfsError::Kind::Encrypted);
    QCOMPARE(data.error->path, path);
}

void TestArchiveBackend::readHead_file_givesTheStart()
{
    const QString zip = Write(
        QStringLiteral("a.zip"),
        {ZipEntry{.name = "第1話/001.jpg", .data = QByteArray("page").repeated(100), .method = 8}});
    ArchiveBackend backend;
    const VfsPath path{zip, QStringLiteral("第1話/001.jpg")};
    VfsData data = backend.ReadHead(path, 6);
    QVERIFY(!data.error);
    QCOMPARE(data.bytes, QByteArray("pagepa"));
    data = backend.ReadHead(path, 1000);
    QVERIFY(!data.error);
    QCOMPARE(data.bytes, QByteArray("page").repeated(100));
}

void TestArchiveBackend::readHead_failure_givesTheReasonAndThePathAskedFor()
{
    const QString zip = Write(QStringLiteral("a.zip"),
                              {ZipEntry{.name = "a\\1.jpg", .data = "1", .encrypted = true}});
    ArchiveBackend backend;
    const VfsPath path{zip, QStringLiteral("a/1.jpg")};
    VfsData data = backend.ReadHead(path, 100);
    QVERIFY(data.error);
    QCOMPARE(data.error->kind, VfsError::Kind::Encrypted);
    QCOMPARE(data.error->path, path);
    data = backend.ReadHead(VfsPath{zip, QStringLiteral("missing.jpg")}, 100);
    QVERIFY(data.error);
    QCOMPARE(data.error->kind, VfsError::Kind::NotFound);
    data = backend.ReadHead(VfsPath{zip, QStringLiteral("a")}, 100);
    QVERIFY(data.error);
    QCOMPARE(data.error->kind, VfsError::Kind::NotAFile);
    data = backend.ReadHead(
        VfsPath{folder_->filePath(QStringLiteral("missing.zip")), QStringLiteral("1.jpg")}, 100);
    QVERIFY(data.error);
    QCOMPARE(data.error->kind, VfsError::Kind::NotFound);
}

void TestArchiveBackend::open_sameArchive_staysOpenOnce()
{
    const QString zip = Write(QStringLiteral("a.zip"), {ZipEntry{.name = "1.jpg", .data = "1"}});
    ArchiveBackend backend;
    backend.List(VfsPath{zip, QString()});
    backend.Read(VfsPath{zip, QStringLiteral("1.jpg")}, 100);
    backend.List(VfsPath{zip, QString()});
    QCOMPARE(backend.GetOpenCount(), 1);
}

void TestArchiveBackend::open_moreThanTheMaximum_closesTheOldest()
{
    ArchiveBackend backend({}, 2);
    for (int i = 1; i <= 3; ++i) {
        const QString zip =
            Write(QStringLiteral("%1.zip").arg(i), {ZipEntry{.name = "1.jpg", .data = "1"}});
        QVERIFY(!backend.List(VfsPath{zip, QString()}).error);
    }
    QCOMPARE(backend.GetOpenCount(), 2);
}

void TestArchiveBackend::open_changedArchive_isOpenedAgain()
{
    const QString zip = Write(QStringLiteral("a.zip"), {ZipEntry{.name = "1.jpg", .data = "old"}});
    ArchiveBackend backend;
    QCOMPARE(backend.Read(VfsPath{zip, QStringLiteral("1.jpg")}, 100).bytes, QByteArray("old"));
    // A new archive in its place: another size.
    Write(QStringLiteral("a.zip"),
          {ZipEntry{.name = "1.jpg", .data = "newer"}, ZipEntry{.name = "2.jpg", .data = "2"}});
    QCOMPARE(backend.Read(VfsPath{zip, QStringLiteral("1.jpg")}, 100).bytes, QByteArray("newer"));
    QCOMPARE(NamesOf(backend.List(VfsPath{zip, QString()}).nodes), QStringList({"1.jpg", "2.jpg"}));
    QCOMPARE(backend.GetOpenCount(), 1);
}

void TestArchiveBackend::closeIdle_closesTheArchives()
{
    const QString zip = Write(QStringLiteral("a.zip"), {ZipEntry{.name = "1.jpg", .data = "1"}});
    ArchiveBackend backend({}, ArchiveBackend::kDefaultMaxOpen, std::chrono::milliseconds(0));
    backend.List(VfsPath{zip, QString()});
    QCOMPARE(backend.GetOpenCount(), 1);
    backend.CloseIdle();
    QCOMPARE(backend.GetOpenCount(), 0);
    // Opened again when needed.
    QCOMPARE(backend.Read(VfsPath{zip, QStringLiteral("1.jpg")}, 100).bytes, QByteArray("1"));
}

void TestArchiveBackend::closeUnder_folderOfAnOpenArchive_closesOnlyThose()
{
    // An open archive keeps its folder from being renamed, moved or deleted
    // on Windows: let go of before a file operation on the folder
    // (docs/milestones/M24-core-fixes.md). One elsewhere stays open.
    QVERIFY(QDir(folder_->path()).mkpath(QStringLiteral("work/sub")));
    QVERIFY(QDir(folder_->path()).mkpath(QStringLiteral("other")));
    const QString inside =
        Write(QStringLiteral("work/sub/a.zip"), {ZipEntry{.name = "1.jpg", .data = "1"}});
    const QString elsewhere =
        Write(QStringLiteral("other/b.zip"), {ZipEntry{.name = "1.jpg", .data = "1"}});
    ArchiveBackend backend;
    backend.List(VfsPath{inside, QString()});
    backend.List(VfsPath{elsewhere, QString()});
    QCOMPARE(backend.GetOpenCount(), 2);
    backend.CloseUnder({QDir::toNativeSeparators(folder_->filePath(QStringLiteral("work")))});
    QCOMPARE(backend.GetOpenCount(), 1);
    QVERIFY(QDir(folder_->path()).rename(QStringLiteral("work"), QStringLiteral("renamed")));
    // The archive itself too.
    backend.CloseUnder({elsewhere});
    QCOMPARE(backend.GetOpenCount(), 0);
}

void TestArchiveBackend::listNames_stopRequested_endsEarlyAndKeepsNothing()
{
    // A cover's listing of a compressed TAR, which decompresses it, stops
    // between its entries when asked: leaving the folder lets go of the read
    // thread (docs/milestones/M24-core-fixes.md, M21-R1).
    QList<LibarchiveEntry> entries;
    for (int i = 0; i < 20; ++i) {
        entries.append(LibarchiveEntry{.raw_name = QByteArray::number(i) + ".jpg",
                                       .data = QByteArray(100, char('a' + i))});
    }
    const QString tar = folder_->filePath(QStringLiteral("pages.tar.gz"));
    QVERIFY(WriteFile(tar, WriteLibarchive(LibarchiveFormat::TarGzip, entries)));
    ArchiveDataCache::Instance().Clear();
    ArchiveBackend backend;
    int asked = 0;
    const VfsListing stopped =
        backend.ListNames(VfsPath{tar, QString()}, [&asked] { return ++asked >= 4; });
    QCOMPARE(asked, 4);  // before taking the turn, then before each entry
    QVERIFY(stopped.error);
    QCOMPARE(backend.GetOpenCount(), 0);
    QCOMPARE(ArchiveDataCache::Instance().GetBytes(), qint64(0));
    // Listed whole when not asked to stop.
    QCOMPARE(backend.List(VfsPath{tar, QString()}).nodes.size(), 20);
}

void TestArchiveBackend::closeIdle_solidArchiveReadPartOfTheWay_staysOpenLonger()
{
    // Opened again, a solid archive read part of the way is decompressed
    // from its start: the one being read stays open for longer, for pages
    // read at a reader's pace (M17's review). The others close as before,
    // and so does it once another is being read (SetReading(), M18.5).
    QTemporaryDir folder;
    const QString solid = folder.filePath(QStringLiteral("solid.7z"));
    QVERIFY(QFile::copy(QStringLiteral(TSUZUKU_SOURCE_DIR "/tests/archives/solid.7z"), solid));
    const QString zip = Write(QStringLiteral("a.zip"), {ZipEntry{.name = "1.jpg", .data = "1"}});
    ArchiveBackend backend({}, ArchiveBackend::kDefaultMaxOpen, std::chrono::milliseconds(0),
                           std::chrono::hours(1));
    backend.SetReading(solid);
    QCOMPARE(backend.Read(VfsPath{solid, QStringLiteral("02.txt")}, 100).bytes,
             QByteArray("page 2 content\n"));
    backend.List(VfsPath{zip, QString()});
    backend.CloseIdle();
    QCOMPARE(backend.GetOpenCount(), 1);  // the 7z
    backend.SetReading(zip);
    QCOMPARE(backend.Read(VfsPath{zip, QStringLiteral("1.jpg")}, 100).bytes, QByteArray("1"));
    backend.CloseIdle();
    QCOMPARE(backend.GetOpenCount(), 0);  // a ZIP costs little to open again
}

void TestArchiveBackend::setReading_anotherArchive_theOneBeforeLetsGoOfItsDecompressor()
{
    // docs/milestones/M18.5-memory.md, 工作項目 4: only the archive being
    // read keeps its decompressor (a 7z's dictionary) between reads; another
    // being read, the one before lets go of it, its index kept.
    QTemporaryDir folder;
    const QString a = folder.filePath(QStringLiteral("a.7z"));
    const QString b = folder.filePath(QStringLiteral("b.7z"));
    QVERIFY(QFile::copy(QStringLiteral(TSUZUKU_SOURCE_DIR "/tests/archives/solid.7z"), a));
    QVERIFY(QFile::copy(QStringLiteral(TSUZUKU_SOURCE_DIR "/tests/archives/solid.7z"), b));
    ArchiveBackend backend;
    backend.SetReading(a);
    QCOMPARE(backend.GetReading(), a);
    QCOMPARE(backend.Read(VfsPath{a, QStringLiteral("02.txt")}, 100).bytes,
             QByteArray("page 2 content\n"));
    QCOMPARE(backend.GetDecompressorCount(), 1);
    backend.SetReading(b);
    QCOMPARE(backend.GetDecompressorCount(), 0);
    QCOMPARE(backend.GetOpenCount(), 1);
}

void TestArchiveBackend::read_archiveNotBeingRead_letsGoOfItsDecompressorWhenDone()
{
    // A cover, the thumbnails of a folder being shown: the archive is read,
    // then lets go of its decompressor; it stays open with its index.
    QTemporaryDir folder;
    const QString archive = folder.filePath(QStringLiteral("a.7z"));
    QVERIFY(QFile::copy(QStringLiteral(TSUZUKU_SOURCE_DIR "/tests/archives/solid.7z"), archive));
    ArchiveBackend backend;
    backend.SetReading(folder.path());  // a folder: no archive is being read
    QCOMPARE(backend.Read(VfsPath{archive, QStringLiteral("02.txt")}, 100).bytes,
             QByteArray("page 2 content\n"));
    QCOMPARE(backend.GetDecompressorCount(), 0);
    QCOMPARE(backend.GetOpenCount(), 1);
}

void TestArchiveBackend::read_archivesNotBeingReadOnTwoThreads_oneAtATime()
{
    // Covers read on several threads: the archives other than the one being
    // read take turns, so that one decompressor at a time is made for them,
    // however many threads read (performance.read_thread_count).
    QTemporaryDir folder;
    QStringList archives;
    for (int i = 0; i < 4; ++i) {
        archives << folder.filePath(QStringLiteral("%1.7z").arg(i));
        QVERIFY(QFile::copy(QStringLiteral(TSUZUKU_SOURCE_DIR "/tests/archives/solid.7z"),
                            archives.last()));
    }
    ArchiveBackend backend;
    backend.SetReading(folder.path());
    std::atomic<int> wrong = 0;
    const auto read_all = [&](int first) {
        for (int round = 0; round < 20; ++round) {
            for (int i = 0; i < archives.size(); ++i) {
                const VfsData data = backend.Read(
                    VfsPath{archives[(first + i) % archives.size()], QStringLiteral("02.txt")},
                    100);
                if (data.error || data.bytes != QByteArray("page 2 content\n")) {
                    ++wrong;
                }
            }
        }
    };
    std::thread other(read_all, 2);
    read_all(0);
    other.join();
    QCOMPARE(wrong.load(), 0);
    QCOMPARE(backend.GetPeakOtherReads(), 1);
    QCOMPARE(backend.GetDecompressorCount(), 0);
}

void TestArchiveBackend::list_archivesNotBeingReadOnTwoThreads_oneAtATime()
{
    // A compressed TAR (and a solid RAR 5) is decompressed to be listed: the
    // archives other than the one being read take turns for it too, as for
    // their reads (M18.5's review: opened for their covers on several
    // threads, each made its decompressor). The one being read does not wait
    // for a turn.
    QList<LibarchiveEntry> pages;
    for (int i = 1; i <= 3; ++i) {
        pages << LibarchiveEntry{.name = QStringLiteral("%1.jpg").arg(i),
                                 .data = QByteArray(2000, char('a' + i))};
    }
    const QByteArray tar = WriteLibarchive(LibarchiveFormat::TarGzip, pages);
    QTemporaryDir folder;
    QStringList archives;
    for (int i = 0; i < 8; ++i) {
        archives << folder.filePath(QStringLiteral("%1.tar.gz").arg(i));
        QFile file(archives.last());
        QVERIFY(file.open(QIODevice::WriteOnly));
        QCOMPARE(file.write(tar), tar.size());
    }
    ArchiveBackend backend;
    backend.SetReading(archives[0]);
    QCOMPARE(backend.List(VfsPath{archives[0], QString()}).nodes.size(), 3);
    QCOMPARE(backend.GetPeakOtherReads(), 0);
    std::atomic<int> wrong = 0;
    const auto list_others = [&](int first) {
        for (int i = 0; i < 7; ++i) {
            const VfsListing listing =
                backend.List(VfsPath{archives[1 + (first + i) % 7], QString()});
            if (listing.error || listing.nodes.size() != 3) {
                ++wrong;
            }
        }
    };
    std::thread other(list_others, 3);
    list_others(0);
    other.join();
    QCOMPARE(wrong.load(), 0);
    QCOMPARE(backend.GetPeakOtherReads(), 1);
}

void TestArchiveBackend::setReading_anotherArchive_theOneBeforeLetsGoOfWhatItDecompressed()
{
    // M18.5-02 (the owner: A): the solid archives' cache keeps what the
    // archive being read decompressed; left, as the pages of a folder left,
    // that goes, its index staying. It stayed until other archives needed
    // the room: 255 MiB after a 7z of 1,000 pages read through.
    QTemporaryDir folder;
    const QString archive = folder.filePath(QStringLiteral("a.7z"));
    QVERIFY(QFile::copy(QStringLiteral(TSUZUKU_SOURCE_DIR "/tests/archives/solid.7z"), archive));
    ArchiveBackend backend;
    backend.SetReading(archive);
    QCOMPARE(backend.Read(VfsPath{archive, QStringLiteral("02.txt")}, 100).bytes,
             QByteArray("page 2 content\n"));
    QVERIFY(ArchiveDataCache::Instance().GetBytes() > 0);
    backend.SetReading(folder.path());
    QCOMPARE(ArchiveDataCache::Instance().GetBytes(), qint64(0));
    // Back in it: decompressed again.
    backend.SetReading(archive);
    QCOMPARE(backend.Read(VfsPath{archive, QStringLiteral("02.txt")}, 100).bytes,
             QByteArray("page 2 content\n"));
}

void TestArchiveBackend::read_archiveNotBeingRead_keepsNothingDecompressed()
{
    // A cover: what was decompressed to read it goes with the decompressor
    // (M18.5-02).
    QTemporaryDir folder;
    const QString archive = folder.filePath(QStringLiteral("a.7z"));
    QVERIFY(QFile::copy(QStringLiteral(TSUZUKU_SOURCE_DIR "/tests/archives/solid.7z"), archive));
    ArchiveBackend backend;
    backend.SetReading(folder.path());
    QCOMPARE(backend.Read(VfsPath{archive, QStringLiteral("02.txt")}, 100).bytes,
             QByteArray("page 2 content\n"));
    QCOMPARE(ArchiveDataCache::Instance().GetBytes(), qint64(0));
}

void TestArchiveBackend::list_compressedTarNotBeingRead_keepsNothingDecompressed()
{
    // A compressed TAR is decompressed to be listed: what that gave is kept
    // for the archive being read only (M18.5-02), not for a cover.
    QList<LibarchiveEntry> pages;
    for (int i = 1; i <= 3; ++i) {
        pages << LibarchiveEntry{.name = QStringLiteral("%1.jpg").arg(i),
                                 .data = QByteArray(2000, char('a' + i))};
    }
    const QByteArray tar = WriteLibarchive(LibarchiveFormat::TarGzip, pages);
    QTemporaryDir folder;
    const QString cover = folder.filePath(QStringLiteral("a.tar.gz"));
    const QString read = folder.filePath(QStringLiteral("b.tar.gz"));
    for (const QString& path : {cover, read}) {
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly));
        QCOMPARE(file.write(tar), tar.size());
    }
    ArchiveBackend backend;
    backend.SetReading(folder.path());
    QCOMPARE(backend.List(VfsPath{cover, QString()}).nodes.size(), 3);
    QCOMPARE(ArchiveDataCache::Instance().GetBytes(), qint64(0));
    backend.SetReading(read);
    QCOMPARE(backend.List(VfsPath{read, QString()}).nodes.size(), 3);
    QVERIFY(ArchiveDataCache::Instance().GetBytes() > 0);
}

void TestArchiveBackend::closeIdle_archiveBeingRead_letsGoOfTheUnusedPass()
{
    // 用完就放 (the owner, 2026-11-27): the archive being read keeps the
    // decompressor of the page read last; the other pass's (the double
    // page's sizes, from the first page) goes once unused for max_idle,
    // the archive staying open.
    ArchiveDataCache::Instance().SetMaxBytes(4 * 2000);  // 4 pages: not the first
    QList<LibarchiveEntry> pages;
    for (int i = 1; i <= 10; ++i) {
        QByteArray data(2000, Qt::Uninitialized);
        for (qsizetype at = 0; at < data.size(); ++at) {
            data[at] = char((at * 7 + i * 13 + (at >> 3) * at) % 251);  // hardly compressible
        }
        pages << LibarchiveEntry{.name = QStringLiteral("%1.jpg").arg(i, 2, 10, QLatin1Char('0')),
                                 .data = data};
    }
    const QString path = folder_->filePath(QStringLiteral("pages.7z"));
    QVERIFY(WriteFile(path, WriteLibarchive(LibarchiveFormat::SevenZip, pages)));
    ArchiveBackend backend({}, ArchiveBackend::kDefaultMaxOpen, std::chrono::milliseconds(0),
                           std::chrono::hours(1));
    backend.SetReading(path);
    QCOMPARE(backend.Read(VfsPath{path, QStringLiteral("07.jpg")}, 1 << 20).bytes, pages[6].data);
    QCOMPARE(backend.ReadHead(VfsPath{path, QStringLiteral("01.jpg")}, 10).bytes,
             pages[0].data.left(10));
    QCOMPARE(backend.GetDecompressorCount(), 2);
    backend.CloseIdle();
    QCOMPARE(backend.GetOpenCount(), 1);
    QCOMPARE(backend.GetDecompressorCount(), 1);
}

void TestArchiveBackend::setOptions_decodesTheNamesAgain()
{
    const QString zip =
        Write(QStringLiteral("a.zip"), {ZipEntry{.name = kShiftJisCover, .data = "1"}});
    ArchiveBackend backend(ArchiveOptions{
        .detect_name_encoding = false, .fallback_name_encoding = FilenameDecoder::Encoding::Big5});
    QVERIFY(
        !NamesOf(backend.List(VfsPath{zip, QString()}).nodes).contains(QStringLiteral("表紙.jpg")));

    backend.SetOptions(ArchiveOptions{});
    QCOMPARE(backend.GetOpenCount(), 0);
    QCOMPARE(backend.GetOptions().detect_name_encoding, true);
    QCOMPARE(NamesOf(backend.List(VfsPath{zip, QString()}).nodes), QStringList({"表紙.jpg"}));
}

void TestArchiveBackend::setNameEncoding_oneArchive_listsItsNamesInThatEncoding()
{
    // For this run of the program, one archive in the encoding chosen
    // (docs/milestones/M17-rar-7z.md, 以其他編碼重新開啟); the others as the
    // options say.
    const QString zip =
        Write(QStringLiteral("a.zip"), {ZipEntry{.name = kShiftJisCover, .data = "1"}});
    const QString other =
        Write(QStringLiteral("b.zip"), {ZipEntry{.name = kShiftJisCover, .data = "1"}});
    ArchiveBackend backend;
    QCOMPARE(NamesOf(backend.List(VfsPath{zip, QString()}).nodes), QStringList({"表紙.jpg"}));
    QCOMPARE(backend.GetOpenCount(), 1);

    backend.SetNameEncoding(zip, FilenameDecoder::Encoding::Gbk);
    QCOMPARE(backend.GetOpenCount(), 0);  // closed: its names change
    const QString gbk = FilenameDecoder(FilenameDecoder::Encoding::Gbk).Decode(kShiftJisCover);
    QVERIFY(gbk != QStringLiteral("表紙.jpg"));
    QCOMPARE(NamesOf(backend.List(VfsPath{zip, QString()}).nodes), QStringList({gbk}));
    QCOMPARE(NamesOf(backend.List(VfsPath{other, QString()}).nodes), QStringList({"表紙.jpg"}));

    backend.SetNameEncoding(zip, std::nullopt);  // the options' again
    QCOMPARE(NamesOf(backend.List(VfsPath{zip, QString()}).nodes), QStringList({"表紙.jpg"}));
}

void TestArchiveBackend::getNameEncoding_opened_knowsTheEncodingsAndWhetherOneIsNeeded()
{
    const QString zip =
        Write(QStringLiteral("a.zip"), {ZipEntry{.name = kShiftJisCover, .data = "1"}});
    const QString utf8 =
        Write(QStringLiteral("b.zip"), {ZipEntry{.name = "表紙.jpg", .data = "1", .utf8 = true}});
    ArchiveBackend backend;
    ArchiveBackend::NameEncoding known = backend.GetNameEncoding(zip);
    QVERIFY(!known.chosen && !known.automatic && !known.legacy_names);  // not opened yet

    backend.List(VfsPath{zip, QString()});
    known = backend.GetNameEncoding(zip);
    QVERIFY(!known.chosen);
    QVERIFY(known.automatic == FilenameDecoder::Encoding::ShiftJis);
    QVERIFY(known.legacy_names == true);

    // Another chosen: the options' is still known, for the menu.
    backend.SetNameEncoding(zip, FilenameDecoder::Encoding::Big5);
    backend.List(VfsPath{zip, QString()});
    known = backend.GetNameEncoding(zip);
    QVERIFY(known.chosen == FilenameDecoder::Encoding::Big5);
    QVERIFY(known.automatic == FilenameDecoder::Encoding::ShiftJis);
    QVERIFY(known.legacy_names == true);

    // Names in UTF-8 need no encoding.
    backend.List(VfsPath{utf8, QString()});
    QVERIFY(backend.GetNameEncoding(utf8).legacy_names == false);
}

void TestArchiveBackend::setOptions_changed_automaticEncodingUnknownUntilOpened()
{
    const QString zip =
        Write(QStringLiteral("a.zip"), {ZipEntry{.name = kShiftJisCover, .data = "1"}});
    ArchiveBackend backend;
    backend.List(VfsPath{zip, QString()});
    QVERIFY(backend.GetNameEncoding(zip).automatic == FilenameDecoder::Encoding::ShiftJis);
    backend.SetOptions(ArchiveOptions{.detect_name_encoding = false,
                                      .fallback_name_encoding = FilenameDecoder::Encoding::Big5});
    QVERIFY(!backend.GetNameEncoding(zip).automatic);
    QVERIFY(backend.GetNameEncoding(zip).legacy_names == true);  // whatever the options
    backend.List(VfsPath{zip, QString()});
    QVERIFY(backend.GetNameEncoding(zip).automatic == FilenameDecoder::Encoding::Big5);
}

void TestArchiveBackend::open_archiveKeptOpen_canBeDeleted()
{
    // Kept open between uses, the archive still does not hold its file
    // (docs/milestones/M9-zip-cbz.md, 壓縮檔的保留與關閉).
    const QString zip = Write(QStringLiteral("a.zip"), {ZipEntry{.name = "1.jpg", .data = "1"}});
    ArchiveBackend backend;
    backend.List(VfsPath{zip, QString()});
    QCOMPARE(backend.GetOpenCount(), 1);
    QVERIFY(QFile::remove(zip));
    const VfsListing listing = backend.List(VfsPath{zip, QString()});
    QVERIFY(listing.error);
    QCOMPARE(listing.error->kind, VfsError::Kind::NotFound);
}

void TestArchiveBackend::read_fromTwoThreads_givesTheContent()
{
    QList<ZipEntry> entries;
    for (int i = 0; i < 20; ++i) {
        entries << ZipEntry{.name = QByteArray::number(i) + ".jpg",
                            .data = QByteArray::number(i).repeated(1000),
                            .method = 8};
    }
    const QString zip = Write(QStringLiteral("a.zip"), entries);
    ArchiveBackend backend;
    std::atomic<int> wrong = 0;
    const auto read_all = [&] {
        for (int round = 0; round < 10; ++round) {
            for (int i = 0; i < 20; ++i) {
                const VfsData data = backend.Read(
                    VfsPath{zip, QString::number(i) + QStringLiteral(".jpg")}, 1 << 20);
                if (data.error || data.bytes != QByteArray::number(i).repeated(1000)) {
                    ++wrong;
                }
            }
        }
    };
    std::thread other(read_all);
    read_all();
    other.join();
    QCOMPARE(wrong.load(), 0);
}

void TestArchiveBackend::holdOff_folderOfAnArchive_cannotOpenItUntilTheHoldEnds()
{
    // A file operation on the folder (docs/milestones/M25-fixes-and-release.md,
    // M24-R5): the archive open and not being read is closed at once, and a
    // cover cannot open it meanwhile; one elsewhere is as before.
    QVERIFY(QDir(folder_->path()).mkpath(QStringLiteral("work/sub")));
    QVERIFY(QDir(folder_->path()).mkpath(QStringLiteral("other")));
    const QString inside =
        Write(QStringLiteral("work/sub/a.zip"), {ZipEntry{.name = "1.jpg", .data = "1"}});
    const QString elsewhere =
        Write(QStringLiteral("other/b.zip"), {ZipEntry{.name = "1.jpg", .data = "1"}});
    ArchiveBackend backend;
    QVERIFY(!backend.List(VfsPath{inside, QString()}).error);
    std::shared_ptr<ArchiveBackend::Hold> hold =
        backend.HoldOff({QDir::toNativeSeparators(folder_->filePath(QStringLiteral("work")))});
    QCOMPARE(backend.GetOpenCount(), 0);
    QVERIFY(backend.IsHeldOff(inside));
    QVERIFY(!backend.IsHeldOff(elsewhere));
    const VfsListing listing = backend.List(VfsPath{inside, QString()});
    QVERIFY(listing.error);
    QCOMPARE(listing.error->kind, VfsError::Kind::Busy);
    const VfsData data = backend.Read(VfsPath{inside, QStringLiteral("1.jpg")}, 100);
    QVERIFY(data.error);
    QCOMPARE(data.error->kind, VfsError::Kind::Busy);
    QVERIFY(!backend.List(VfsPath{elsewhere, QString()}).error);
    QVERIFY(hold->WaitUntilClosed(std::chrono::milliseconds(0)));
    QVERIFY(QDir(folder_->path()).rename(QStringLiteral("work"), QStringLiteral("renamed")));
    hold.reset();
    const QString moved = folder_->filePath(QStringLiteral("renamed/sub/a.zip"));
    QVERIFY(!backend.IsHeldOff(moved));
    QVERIFY(!backend.List(VfsPath{moved, QString()}).error);
}

void TestArchiveBackend::holdOff_archiveBeingOpened_isStoppedAndClosed()
{
    // A cover's listing that decompresses the archive (a compressed TAR) has
    // it open when the hold starts: asked to stop, it closes it, which the
    // operation waits for (M24-R5).
    QVERIFY(QDir(folder_->path()).mkpath(QStringLiteral("work")));
    QList<LibarchiveEntry> entries;
    for (int i = 0; i < 20; ++i) {
        entries.append(LibarchiveEntry{.raw_name = QByteArray::number(i) + ".jpg",
                                       .data = QByteArray(100, char('a' + i))});
    }
    const QString tar = folder_->filePath(QStringLiteral("work/pages.tar.gz"));
    QVERIFY(WriteFile(tar, WriteLibarchive(LibarchiveFormat::TarGzip, entries)));
    ArchiveBackend backend;
    QSemaphore asked;
    QSemaphore go_on;
    VfsListing listing;
    std::thread cover([&] {
        listing = backend.ListNames(VfsPath{tar, QString()}, [&] {
            asked.release();
            go_on.acquire();
            return false;
        });
    });
    const auto join = qScopeGuard([&] {
        go_on.release(1000);
        if (cover.joinable()) {
            cover.join();
        }
    });
    QVERIFY(asked.tryAcquire(1, 10'000));  // being opened
    std::shared_ptr<ArchiveBackend::Hold> hold =
        backend.HoldOff({folder_->filePath(QStringLiteral("work"))});
    QVERIFY(!hold->WaitUntilClosed(std::chrono::milliseconds(0)));
    go_on.release(1000);  // the listing goes on, and stops: held off
    QVERIFY(hold->WaitUntilClosed(std::chrono::seconds(10)));
    cover.join();
    QVERIFY(listing.error);
    QCOMPARE(listing.error->kind, VfsError::Kind::Busy);
    QCOMPARE(backend.GetOpenCount(), 0);
    QVERIFY(QDir(folder_->path()).rename(QStringLiteral("work"), QStringLiteral("renamed")));
}

void TestArchiveBackend::holdOff_archiveReadOutOfTheOpenOnes_waitedFor()
{
    // An archive being read, no longer among the open ones (the options
    // changed meanwhile; more opened since): the operation waits for its
    // read too (M31.5, VFS-05: it did not).
    QVERIFY(QDir(folder_->path()).mkpath(QStringLiteral("work")));
    const QString seven = folder_->filePath(QStringLiteral("work/pages.7z"));
    QVERIFY(WriteFile(seven, WriteLibarchive(LibarchiveFormat::SevenZip,
                                             {LibarchiveEntry{.raw_name = "1.jpg",
                                                              .data = QByteArray(100, 'a')}})));
    QList<LibarchiveEntry> entries;
    for (int i = 0; i < 20; ++i) {
        entries.append(LibarchiveEntry{.raw_name = QByteArray::number(i) + ".jpg",
                                       .data = QByteArray(100, char('a' + i))});
    }
    const QString tar = folder_->filePath(QStringLiteral("other.tar.gz"));
    QVERIFY(WriteFile(tar, WriteLibarchive(LibarchiveFormat::TarGzip, entries)));
    ArchiveBackend backend;
    // A cover's listing that decompresses the archive: it takes the others'
    // turn and waits there.
    QSemaphore in_turn;
    QSemaphore go_on;
    int asked = 0;
    std::thread cover([&] {
        backend.ListNames(VfsPath{tar, QString()}, [&] {
            if (++asked == 2) {  // its turn taken
                in_turn.release();
                go_on.acquire();
            }
            return false;
        });
    });
    VfsData read;
    std::thread reader;
    const auto join = qScopeGuard([&] {
        go_on.release(1000);
        if (cover.joinable()) {
            cover.join();
        }
        if (reader.joinable()) {
            reader.join();
        }
    });
    QVERIFY(in_turn.tryAcquire(1, 10'000));
    // Read meanwhile: open, it waits for the turn.
    reader =
        std::thread([&] { read = backend.Read(VfsPath{seven, QStringLiteral("1.jpg")}, 1000); });
    QTRY_COMPARE(backend.GetOpenCount(), 1);
    backend.SetOptions(backend.GetOptions());  // out of the open ones, read still
    QCOMPARE(backend.GetOpenCount(), 0);
    std::shared_ptr<ArchiveBackend::Hold> hold = backend.HoldOff({seven});
    QVERIFY(!hold->WaitUntilClosed(std::chrono::milliseconds(0)));
    go_on.release(1000);
    QVERIFY(hold->WaitUntilClosed(std::chrono::seconds(10)));
    reader.join();
    QVERIFY(!read.error);
    QCOMPARE(read.bytes, QByteArray(100, 'a'));
}

}  // namespace tsuzuku

QTEST_GUILESS_MAIN(tsuzuku::TestArchiveBackend)
#include "test_ArchiveBackend.moc"
