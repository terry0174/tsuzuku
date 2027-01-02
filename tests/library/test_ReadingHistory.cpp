#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

#include <memory>

#include "library/ReadingHistory.h"

namespace tsuzuku {

namespace {

VfsPath Book(const QString& name)
{
    return VfsPath{QStringLiteral("D:/漫畫/作品A/") + name, QString()};
}

QByteArray ReadFile(const QString& path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        return {};
    }
    return file.readAll();
}

void WriteFile(const QString& path, const QByteArray& data)
{
    QFile file(path);
    QVERIFY2(file.open(QIODevice::WriteOnly), qPrintable(path));
    file.write(data);
}

QJsonObject EntryJson(const QString& host, const QString& page, int index, int count)
{
    return QJsonObject{
        {QStringLiteral("location"),
         QJsonObject{{QStringLiteral("host"), host}, {QStringLiteral("inner"), QString()}}},
        {QStringLiteral("page_name"), page},
        {QStringLiteral("page_index"), index},
        {QStringLiteral("total_pages"), count},
        {QStringLiteral("updated"), QStringLiteral("2026-11-20T10:30:00Z")},
    };
}

QByteArray HistoryJson(const QJsonArray& entries)
{
    return QJsonDocument(QJsonObject{{QStringLiteral("version"), QStringLiteral("1.0")},
                                     {QStringLiteral("entries"), entries}})
        .toJson();
}

}  // namespace

class TestReadingHistory : public QObject {
    Q_OBJECT

private slots:
    void load_laterMajorVersion_readButNotWrittenBack();
    void save_firstOfTheSession_keepsTheFileBeforeAsBak();
    void save_fileUnreadableAtTheStart_theBakOfTheRunBeforeKept_data();
    void save_fileUnreadableAtTheStart_theBakOfTheRunBeforeKept();
    void load_moreThanTheLimit_keptUntilTheLimitChanges();
    void clearAndRemove_afterLoadingPastTheLimit_theLimitAgain();
    void save_cannotWrite_toldOnceUntilWritten();
    void renamePaths_folderRenamed_entriesInItFollow();
    void renamePaths_pageRenamed_itsNameFollows();
    void renamePaths_pageMovedToAnotherFolder_leftAsItWas();
    void renamePaths_twiceAfterwards_theNewerKept();
    void init();

    void load_missingFile_isEmpty();
    void update_newLocation_comesFirst();
    void update_locationReadBefore_movesFirstWithItsNewPage();
    void update_hostInAnotherCase_isTheSameLocationOnWindowsOnly();
    void update_pastTheLimit_dropsTheOldest();
    void update_samePageAgain_changesNothing();
    void update_readingMode_isWrittenAndReadBack();
    void update_readToTheEnd_isWrittenAndReadBack();
    void update_samePageInTheOtherMode_isWritten();
    void load_noOrUnknownMode_isThePreviewMode();
    void load_noFinished_isNotReadToTheEnd();
    void update_noPages_isIgnored();
    void update_indexPastTheLastPage_isTheLastPage();
    void update_pagesInARow_areWrittenOnceAfterTheDelay();
    void save_thenLoad_givesTheSameEntries();
    void find_location_givesItsEntry();
    void clear_entries_areGoneAndWrittenAtOnce();
    void destructor_pendingChange_isWritten();
    void load_notJson_movesTheFileAsideAndStartsEmpty();
    void load_entriesNotValid_areSkipped();
    void load_locationWrittenOtherwise_isCleaned();
    void load_tooManyEntries_keepsTheNewest();
    void load_fileIsAFolder_refusesToSave();
    void saveNow_fileRefused_logsNothingMore();
    void setSaveEnabled_off_keepsTheFileAsItIs();
    void maxEntries_notSet_is200();
    void setMaxEntries_fewerThanListed_dropsTheOldestAndWritesIt();
    void setMaxEntries_more_changesNothing();
    void setMaxEntries_beforeLoad_keepsThatManyOfTheFile();
    void remove_locations_areGoneAndWrittenAtOnce();
    void remove_noneListed_changesNothing();

private:
    QString HistoryFile() const { return dir_->filePath(QStringLiteral("data/history.json")); }

    std::unique_ptr<QTemporaryDir> dir_;
};

void TestReadingHistory::init()
{
    dir_ = std::make_unique<QTemporaryDir>();
    QVERIFY(dir_->isValid());
}

void TestReadingHistory::load_missingFile_isEmpty()
{
    ReadingHistory history(HistoryFile());
    const ReadingHistory::LoadResult result = history.Load();

    QVERIFY(history.GetEntries().isEmpty());
    QVERIFY(result.warnings.isEmpty());
    QVERIFY(result.backup_file.isEmpty());
    QVERIFY(!history.IsSavePending());
}

void TestReadingHistory::update_newLocation_comesFirst()
{
    ReadingHistory history(HistoryFile());
    history.Load();
    QSignalSpy changed(&history, &ReadingHistory::Changed);

    history.Update(Book(QStringLiteral("第01卷.zip")), QStringLiteral("045.jpg"), 44, 180);
    history.Update(Book(QStringLiteral("第02卷.zip")), QStringLiteral("003.jpg"), 2, 160);

    QCOMPARE(changed.count(), 2);
    const QList<ReadingHistory::Entry>& entries = history.GetEntries();
    QCOMPARE(entries.size(), 2);
    QCOMPARE(entries[0].location, Book(QStringLiteral("第02卷.zip")));
    QCOMPARE(entries[0].page_name, QStringLiteral("003.jpg"));
    QCOMPARE(entries[0].page_index, 2);
    QCOMPARE(entries[0].page_count, 160);
    QVERIFY(entries[0].updated.isValid());
    QCOMPARE(entries[0].updated.timeSpec(), Qt::UTC);
    QCOMPARE(entries[1].location, Book(QStringLiteral("第01卷.zip")));
    QCOMPARE(entries[1].page_name, QStringLiteral("045.jpg"));
    QVERIFY(history.IsSavePending());
}

void TestReadingHistory::update_locationReadBefore_movesFirstWithItsNewPage()
{
    ReadingHistory history(HistoryFile());
    history.Load();
    history.Update(Book(QStringLiteral("第01卷.zip")), QStringLiteral("045.jpg"), 44, 180);
    history.Update(Book(QStringLiteral("第02卷.zip")), QStringLiteral("003.jpg"), 2, 160);

    history.Update(Book(QStringLiteral("第01卷.zip")), QStringLiteral("046.jpg"), 45, 180);

    const QList<ReadingHistory::Entry>& entries = history.GetEntries();
    QCOMPARE(entries.size(), 2);
    QCOMPARE(entries[0].location, Book(QStringLiteral("第01卷.zip")));
    QCOMPARE(entries[0].page_name, QStringLiteral("046.jpg"));
    QCOMPARE(entries[0].page_index, 45);
    QCOMPARE(entries[1].location, Book(QStringLiteral("第02卷.zip")));
}

void TestReadingHistory::update_hostInAnotherCase_isTheSameLocationOnWindowsOnly()
{
    ReadingHistory history(HistoryFile());
    history.Load();
    history.Update(VfsPath{QStringLiteral("D:/漫畫/Book"), QString()}, QStringLiteral("1.jpg"), 0,
                   10);

    history.Update(VfsPath{QStringLiteral("D:/漫畫/BOOK"), QString()}, QStringLiteral("2.jpg"), 1,
                   10);

#ifdef Q_OS_WIN
    QCOMPARE(history.GetEntries().size(), 1);
    // As the location is now: the case of the folder as listed last.
    QCOMPARE(history.GetEntries()[0].location.host, QStringLiteral("D:/漫畫/BOOK"));
#else
    QCOMPARE(history.GetEntries().size(), 2);
#endif
    QCOMPARE(history.GetEntries()[0].page_name, QStringLiteral("2.jpg"));
}

void TestReadingHistory::update_pastTheLimit_dropsTheOldest()
{
    ReadingHistory history(HistoryFile());
    history.Load();
    // 200 since M30 (docs/milestones/M30-startup-history.md, 設計重點 3.1).
    const int most = ReadingHistory::kDefaultMaxEntries;
    for (int i = 1; i <= most + 1; ++i) {
        history.Update(Book(QStringLiteral("第%1卷").arg(i)), QStringLiteral("001.jpg"), 0, 20);
    }

    const QList<ReadingHistory::Entry>& entries = history.GetEntries();
    QCOMPARE(entries.size(), most);
    QCOMPARE(entries.first().location, Book(QStringLiteral("第%1卷").arg(most + 1)));
    QCOMPARE(entries.last().location, Book(QStringLiteral("第2卷")));
}

void TestReadingHistory::update_samePageAgain_changesNothing()
{
    ReadingHistory history(HistoryFile());
    history.Load();
    history.Update(Book(QStringLiteral("第01卷.zip")), QStringLiteral("045.jpg"), 44, 180);
    QVERIFY(history.Save());
    QSignalSpy changed(&history, &ReadingHistory::Changed);

    // Shown again (the window resized, the page reloaded): nothing to write.
    history.Update(Book(QStringLiteral("第01卷.zip")), QStringLiteral("045.jpg"), 44, 180);

    QCOMPARE(changed.count(), 0);
    QVERIFY(!history.IsSavePending());
}

void TestReadingHistory::update_readingMode_isWrittenAndReadBack()
{
    // M14: the mode the book was read in, "preview" or "reading", to open it
    // in again.
    ReadingHistory first(HistoryFile());
    first.Load();
    first.Update(Book(QStringLiteral("第01卷")), QStringLiteral("045.jpg"), 44, 180);
    first.Update(Book(QStringLiteral("第02卷")), QStringLiteral("003.jpg"), 2, 160,
                 ReadingHistory::Mode::Reading);
    QCOMPARE(first.GetEntries()[0].mode, ReadingHistory::Mode::Reading);
    QCOMPARE(first.GetEntries()[1].mode, ReadingHistory::Mode::Preview);
    QVERIFY(first.Save());

    const QJsonArray entries = QJsonDocument::fromJson(ReadFile(HistoryFile()))
                                   .object()[QStringLiteral("entries")]
                                   .toArray();
    QCOMPARE(entries[0].toObject()[QStringLiteral("mode")].toString(), QStringLiteral("reading"));
    QCOMPARE(entries[1].toObject()[QStringLiteral("mode")].toString(), QStringLiteral("preview"));
    ReadingHistory second(HistoryFile());
    second.Load();
    QCOMPARE(second.GetEntries()[0].mode, ReadingHistory::Mode::Reading);
    QCOMPARE(second.GetEntries()[1].mode, ReadingHistory::Mode::Preview);
}

void TestReadingHistory::update_samePageInTheOtherMode_isWritten()
{
    ReadingHistory history(HistoryFile());
    history.Load();
    history.Update(Book(QStringLiteral("第01卷.zip")), QStringLiteral("045.jpg"), 44, 180);
    QVERIFY(history.Save());
    QSignalSpy changed(&history, &ReadingHistory::Changed);

    // The same page, now in the reading mode (3): opened in it next time.
    history.Update(Book(QStringLiteral("第01卷.zip")), QStringLiteral("045.jpg"), 44, 180,
                   ReadingHistory::Mode::Reading);

    QCOMPARE(changed.count(), 1);
    QVERIFY(history.IsSavePending());
    QCOMPARE(history.GetEntries().size(), 1);
    QCOMPARE(history.GetEntries()[0].mode, ReadingHistory::Mode::Reading);
}

void TestReadingHistory::update_readToTheEnd_isWrittenAndReadBack()
{
    // docs/milestones/M30-startup-history.md, M30-15: read to the end, as
    // the window tells it, written ("finished") and read back; the same page
    // not to the end any more is written too.
    ReadingHistory first(HistoryFile());
    first.Load();
    first.Update(Book(QStringLiteral("第01卷")), QStringLiteral("180.jpg"), 179, 180,
                 ReadingHistory::Mode::Preview, true);
    QVERIFY(first.GetEntries()[0].finished);
    QVERIFY(first.Save());
    const QJsonArray entries = QJsonDocument::fromJson(ReadFile(HistoryFile()))
                                   .object()[QStringLiteral("entries")]
                                   .toArray();
    QCOMPARE(entries[0].toObject()[QStringLiteral("finished")].toBool(), true);
    ReadingHistory second(HistoryFile());
    second.Load();
    QVERIFY(second.GetEntries()[0].finished);

    first.Update(Book(QStringLiteral("第01卷")), QStringLiteral("180.jpg"), 179, 180,
                 ReadingHistory::Mode::Preview, false);
    QVERIFY(!first.GetEntries()[0].finished);
}

void TestReadingHistory::load_noFinished_isNotReadToTheEnd()
{
    // Written before 1.6.0, without "finished": not read to the end.
    QVERIFY(QDir().mkpath(QFileInfo(HistoryFile()).absolutePath()));
    WriteFile(HistoryFile(), HistoryJson({EntryJson(QStringLiteral("D:/漫畫/作品A/第01卷"),
                                                    QStringLiteral("180.jpg"), 179, 180)}));
    ReadingHistory history(HistoryFile());
    history.Load();
    QCOMPARE(history.GetEntries().size(), 1);
    QVERIFY(!history.GetEntries()[0].finished);
}

void TestReadingHistory::load_noOrUnknownMode_isThePreviewMode()
{
    // Entries written before M14 have no mode; one not known is the preview
    // mode too, the entry kept.
    QVERIFY(QDir().mkpath(QFileInfo(HistoryFile()).absolutePath()));
    QJsonObject unknown =
        EntryJson(QStringLiteral("D:/漫畫/作品A/第02卷"), QStringLiteral("003.jpg"), 2, 160);
    unknown[QStringLiteral("mode")] = QStringLiteral("scroll");
    QJsonObject reading =
        EntryJson(QStringLiteral("D:/漫畫/作品A/第03卷"), QStringLiteral("001.jpg"), 0, 20);
    reading[QStringLiteral("mode")] = QStringLiteral("reading");
    WriteFile(HistoryFile(), HistoryJson({EntryJson(QStringLiteral("D:/漫畫/作品A/第01卷"),
                                                    QStringLiteral("045.jpg"), 44, 180),
                                          unknown, reading}));
    ReadingHistory history(HistoryFile());
    const ReadingHistory::LoadResult result = history.Load();

    QCOMPARE(history.GetEntries().size(), 3);
    QCOMPARE(history.GetEntries()[0].mode, ReadingHistory::Mode::Preview);
    QCOMPARE(history.GetEntries()[1].mode, ReadingHistory::Mode::Preview);
    QCOMPARE(history.GetEntries()[2].mode, ReadingHistory::Mode::Reading);
    QVERIFY2(result.warnings.isEmpty(), qPrintable(result.warnings.join(u'\n')));
}

void TestReadingHistory::update_noPages_isIgnored()
{
    ReadingHistory history(HistoryFile());
    history.Load();

    history.Update(Book(QStringLiteral("空的")), QString(), 0, 0);

    QVERIFY(history.GetEntries().isEmpty());
    QVERIFY(!history.IsSavePending());
}

void TestReadingHistory::update_indexPastTheLastPage_isTheLastPage()
{
    ReadingHistory history(HistoryFile());
    history.Load();

    history.Update(Book(QStringLiteral("第01卷.zip")), QStringLiteral("x.jpg"), 30, 20);
    history.Update(Book(QStringLiteral("第02卷.zip")), QStringLiteral("y.jpg"), -3, 20);

    QCOMPARE(history.Find(Book(QStringLiteral("第01卷.zip")))->page_index, 19);
    QCOMPARE(history.Find(Book(QStringLiteral("第02卷.zip")))->page_index, 0);
}

void TestReadingHistory::update_pagesInARow_areWrittenOnceAfterTheDelay()
{
    ReadingHistory history(HistoryFile());
    history.Load();
    history.SetSaveDelay(200);
    QSignalSpy saved(&history, &ReadingHistory::Saved);

    for (int i = 0; i < 5; ++i) {
        history.Update(Book(QStringLiteral("第01卷.zip")), QStringLiteral("%1.jpg").arg(i + 1), i,
                       20);
    }
    QVERIFY(!QFileInfo::exists(HistoryFile()));  // not at once

    QVERIFY(saved.wait());
    QCOMPARE(saved.count(), 1);
    QVERIFY(!history.IsSavePending());
    const QJsonArray entries = QJsonDocument::fromJson(ReadFile(HistoryFile()))
                                   .object()[QStringLiteral("entries")]
                                   .toArray();
    QCOMPARE(entries.size(), 1);
    QCOMPARE(entries[0].toObject()[QStringLiteral("page_name")].toString(),
             QStringLiteral("5.jpg"));
    // Nothing more to write afterwards.
    QVERIFY(!saved.wait(400));
}

void TestReadingHistory::save_thenLoad_givesTheSameEntries()
{
    ReadingHistory first(HistoryFile());
    first.Load();
    first.Update(
        VfsPath{QStringLiteral("D:/漫畫/作品A/第03卷.zip"), QStringLiteral("作品A 第03巻")},
        QStringLiteral("012.jpg"), 11, 200);
    first.Update(Book(QStringLiteral("第01卷")), QStringLiteral("045.jpg"), 44, 180);
    QString error;
    QVERIFY2(first.Save(&error), qPrintable(error));
    QVERIFY(!first.IsSavePending());

    ReadingHistory second(HistoryFile());
    const ReadingHistory::LoadResult result = second.Load();

    QVERIFY2(result.warnings.isEmpty(), qPrintable(result.warnings.join(u'\n')));
    QCOMPARE(second.GetEntries().size(), 2);
    for (int i = 0; i < 2; ++i) {
        const ReadingHistory::Entry& saved = first.GetEntries()[i];
        const ReadingHistory::Entry& loaded = second.GetEntries()[i];
        QCOMPARE(loaded.location, saved.location);
        QCOMPARE(loaded.page_name, saved.page_name);
        QCOMPARE(loaded.page_index, saved.page_index);
        QCOMPARE(loaded.page_count, saved.page_count);
        QCOMPARE(loaded.updated.toString(Qt::ISODate), saved.updated.toString(Qt::ISODate));
    }
    // The format of docs/project_plan.md (閱讀歷史).
    const QJsonObject root = QJsonDocument::fromJson(ReadFile(HistoryFile())).object();
    QCOMPARE(root[QStringLiteral("version")].toString(), QStringLiteral("1.0"));
    const QJsonObject entry = root[QStringLiteral("entries")].toArray()[0].toObject();
    QCOMPARE(entry[QStringLiteral("location")].toObject()[QStringLiteral("host")].toString(),
             QStringLiteral("D:/漫畫/作品A/第01卷"));
    QCOMPARE(entry[QStringLiteral("total_pages")].toInt(), 180);
    QVERIFY(entry[QStringLiteral("updated")].toString().endsWith(u'Z'));
}

void TestReadingHistory::find_location_givesItsEntry()
{
    ReadingHistory history(HistoryFile());
    history.Load();
    history.Update(Book(QStringLiteral("第01卷.zip")), QStringLiteral("045.jpg"), 44, 180);

    const ReadingHistory::Entry* entry = history.Find(Book(QStringLiteral("第01卷.zip")));
    QVERIFY(entry != nullptr);
    QCOMPARE(entry->page_name, QStringLiteral("045.jpg"));
    QVERIFY(history.Find(Book(QStringLiteral("第02卷.zip"))) == nullptr);
    // Inside the archive is another location.
    QVERIFY(history.Find(VfsPath{Book(QStringLiteral("第01卷.zip")).host,
                                 QStringLiteral("第1話")}) == nullptr);
}

void TestReadingHistory::clear_entries_areGoneAndWrittenAtOnce()
{
    ReadingHistory history(HistoryFile());
    history.Load();
    history.Update(Book(QStringLiteral("第01卷.zip")), QStringLiteral("045.jpg"), 44, 180);
    QVERIFY(history.Save());
    QSignalSpy changed(&history, &ReadingHistory::Changed);

    history.Clear();

    QCOMPARE(changed.count(), 1);
    QVERIFY(history.GetEntries().isEmpty());
    QVERIFY(!history.IsSavePending());
    QVERIFY(QJsonDocument::fromJson(ReadFile(HistoryFile()))
                .object()[QStringLiteral("entries")]
                .toArray()
                .isEmpty());
}

void TestReadingHistory::destructor_pendingChange_isWritten()
{
    {
        ReadingHistory history(HistoryFile());
        history.Load();
        history.Update(Book(QStringLiteral("第01卷.zip")), QStringLiteral("045.jpg"), 44, 180);
    }

    ReadingHistory again(HistoryFile());
    again.Load();
    QCOMPARE(again.GetEntries().size(), 1);
    QCOMPARE(again.GetEntries()[0].page_name, QStringLiteral("045.jpg"));
}

void TestReadingHistory::load_notJson_movesTheFileAsideAndStartsEmpty()
{
    QVERIFY(QDir().mkpath(QFileInfo(HistoryFile()).absolutePath()));
    WriteFile(HistoryFile(), "{ not json");

    ReadingHistory history(HistoryFile());
    const ReadingHistory::LoadResult result = history.Load();

    QVERIFY(history.GetEntries().isEmpty());
    QVERIFY(!result.backup_file.isEmpty());
    QCOMPARE(ReadFile(result.backup_file), QByteArray("{ not json"));
    QVERIFY(!QFileInfo::exists(HistoryFile()));
    QCOMPARE(result.warnings.size(), 1);
    // A new history can be written.
    history.Update(Book(QStringLiteral("第01卷.zip")), QStringLiteral("045.jpg"), 44, 180);
    QVERIFY(history.Save());
    QVERIFY(QFileInfo::exists(HistoryFile()));
}

void TestReadingHistory::load_entriesNotValid_areSkipped()
{
    QVERIFY(QDir().mkpath(QFileInfo(HistoryFile()).absolutePath()));
    QJsonObject no_host = EntryJson(QString(), QStringLiteral("1.jpg"), 0, 10);
    QJsonObject no_pages = EntryJson(QStringLiteral("D:/b"), QStringLiteral("1.jpg"), 0, 0);
    QJsonObject not_numbers = EntryJson(QStringLiteral("D:/c"), QStringLiteral("1.jpg"), 0, 10);
    not_numbers[QStringLiteral("page_index")] = QStringLiteral("first");
    WriteFile(HistoryFile(), HistoryJson(QJsonArray{
                                 EntryJson(QStringLiteral("D:/a"), QStringLiteral("5.jpg"), 4, 10),
                                 no_host,
                                 QStringLiteral("not an object"),
                                 no_pages,
                                 not_numbers,
                                 // Listed twice: the first, newer one counts.
                                 EntryJson(QStringLiteral("D:/a"), QStringLiteral("9.jpg"), 8, 10),
                                 EntryJson(QStringLiteral("D:/d"), QStringLiteral("2.jpg"), 1, 10),
                             }));

    ReadingHistory history(HistoryFile());
    const ReadingHistory::LoadResult result = history.Load();

    QCOMPARE(history.GetEntries().size(), 2);
    QCOMPARE(history.GetEntries()[0].location.host, QStringLiteral("D:/a"));
    QCOMPARE(history.GetEntries()[0].page_name, QStringLiteral("5.jpg"));
    QCOMPARE(history.GetEntries()[1].location.host, QStringLiteral("D:/d"));
    QCOMPARE(result.warnings.size(), 5);
    QVERIFY(result.backup_file.isEmpty());  // the file itself is fine
}

void TestReadingHistory::load_locationWrittenOtherwise_isCleaned()
{
    // LB-06 (M31.5): as the bookmarks', a location edited in the file
    // (backslashes, a separator at the end) is read as a path typed is; the
    // same book written two ways is one entry, the newer.
    QVERIFY(QDir().mkpath(QFileInfo(HistoryFile()).absolutePath()));
    const QString book = dir_->filePath(QStringLiteral("漫畫/作品A"));
    WriteFile(HistoryFile(), HistoryJson(QJsonArray{
                                 EntryJson(QDir::toNativeSeparators(book) + QDir::separator(),
                                           QStringLiteral("5.jpg"), 4, 10),
                                 EntryJson(book, QStringLiteral("2.jpg"), 1, 10),
                             }));
    ReadingHistory history(HistoryFile());
    history.Load();
    QCOMPARE(history.GetEntries().size(), 1);
    QCOMPARE(history.GetEntries()[0].location.host, book);
    QCOMPARE(history.GetEntries()[0].page_name, QStringLiteral("5.jpg"));
}

void TestReadingHistory::load_tooManyEntries_keepsTheNewest()
{
    QVERIFY(QDir().mkpath(QFileInfo(HistoryFile()).absolutePath()));
    // As many as the largest limit when loaded, whatever the limit (docs/
    // milestones/M31-bug-fixes.md).
    QJsonArray entries;
    const int most = ReadingHistory::kLargestMaxEntries;
    for (int i = 0; i < most + 2; ++i) {
        entries.append(EntryJson(QStringLiteral("D:/%1").arg(i), QStringLiteral("1.jpg"), 0, 10));
    }
    WriteFile(HistoryFile(), HistoryJson(entries));

    ReadingHistory history(HistoryFile());
    history.Load();

    QCOMPARE(history.GetEntries().size(), most);
    QCOMPARE(history.GetEntries().first().location.host, QStringLiteral("D:/0"));
    QCOMPARE(history.GetEntries().last().location.host, QStringLiteral("D:/%1").arg(most - 1));
}

void TestReadingHistory::load_fileIsAFolder_refusesToSave()
{
    QVERIFY(QDir().mkpath(HistoryFile()));

    ReadingHistory history(HistoryFile());
    const ReadingHistory::LoadResult result = history.Load();
    history.Update(Book(QStringLiteral("第01卷.zip")), QStringLiteral("045.jpg"), 44, 180);
    QString error;
    const bool saved = history.Save(&error);

    QCOMPARE(result.warnings.size(), 1);
    QVERIFY(!saved);
    QVERIFY(!error.isEmpty());
    QVERIFY(QFileInfo(HistoryFile()).isDir());
}

void TestReadingHistory::saveNow_fileRefused_logsNothingMore()
{
    // Load() said why it is not saved: not again at each location, nor when
    // the window closes.
    QVERIFY(QDir().mkpath(HistoryFile()));
    ReadingHistory history(HistoryFile());
    QCOMPARE(history.Load().warnings.size(), 1);
    QTest::failOnWarning();

    for (int page = 1; page <= 3; ++page) {
        history.Update(Book(QStringLiteral("第01卷.zip")),
                       QStringLiteral("%1.jpg").arg(page, 3, 10, QLatin1Char('0')), page - 1, 180);
        history.SaveNow();
    }
    history.Clear();

    QVERIFY(QFileInfo(HistoryFile()).isDir());
}

void TestReadingHistory::setSaveEnabled_off_keepsTheFileAsItIs()
{
    QVERIFY(QDir().mkpath(QFileInfo(HistoryFile()).absolutePath()));
    const QByteArray before =
        HistoryJson(QJsonArray{EntryJson(QStringLiteral("D:/a"), QStringLiteral("5.jpg"), 4, 10)});
    WriteFile(HistoryFile(), before);
    {
        ReadingHistory history(HistoryFile());
        history.SetSaveEnabled(false);
        history.Load();
        history.SetSaveDelay(0);

        history.Update(Book(QStringLiteral("第01卷.zip")), QStringLiteral("045.jpg"), 44, 180);
        history.Clear();
        history.Update(Book(QStringLiteral("第02卷.zip")), QStringLiteral("001.jpg"), 0, 180);
        QVERIFY(history.Save());  // nothing to write

        // In memory, it is as usual.
        QCOMPARE(history.GetEntries().size(), 1);
        QVERIFY(!history.IsSavePending());
    }
    QCOMPARE(ReadFile(HistoryFile()), before);
}

void TestReadingHistory::maxEntries_notSet_is200()
{
    // docs/milestones/M30-startup-history.md, 設計重點 3.1: 10 before.
    ReadingHistory history(HistoryFile());
    QCOMPARE(history.GetMaxEntries(), 200);
    QCOMPARE(ReadingHistory::kDefaultMaxEntries, 200);
}

void TestReadingHistory::setMaxEntries_fewerThanListed_dropsTheOldestAndWritesIt()
{
    ReadingHistory history(HistoryFile());
    history.Load();
    for (int i = 1; i <= 5; ++i) {
        history.Update(Book(QStringLiteral("第%1卷").arg(i)), QStringLiteral("001.jpg"), 0, 20);
    }
    QVERIFY(history.Save());
    QSignalSpy changed(&history, &ReadingHistory::Changed);

    history.SetMaxEntries(3);

    QCOMPARE(history.GetMaxEntries(), 3);
    QCOMPARE(changed.count(), 1);
    const QList<ReadingHistory::Entry>& entries = history.GetEntries();
    QCOMPARE(entries.size(), 3);
    QCOMPARE(entries.first().location, Book(QStringLiteral("第5卷")));
    QCOMPARE(entries.last().location, Book(QStringLiteral("第3卷")));
    QVERIFY(history.IsSavePending());  // written after the delay, as a page turned
    // The next one read: still three.
    history.Update(Book(QStringLiteral("第6卷")), QStringLiteral("001.jpg"), 0, 20);
    QCOMPARE(history.GetEntries().size(), 3);
    QCOMPARE(history.GetEntries().last().location, Book(QStringLiteral("第4卷")));
}

void TestReadingHistory::setMaxEntries_more_changesNothing()
{
    ReadingHistory history(HistoryFile());
    history.Load();
    history.Update(Book(QStringLiteral("第1卷")), QStringLiteral("001.jpg"), 0, 20);
    QVERIFY(history.Save());
    QSignalSpy changed(&history, &ReadingHistory::Changed);

    history.SetMaxEntries(1000);
    history.SetMaxEntries(1);  // as many as there are

    QCOMPARE(changed.count(), 0);
    QCOMPARE(history.GetEntries().size(), 1);
    QVERIFY(!history.IsSavePending());
    // At least one.
    history.SetMaxEntries(0);
    QCOMPARE(history.GetMaxEntries(), 1);
    QCOMPARE(history.GetEntries().size(), 1);
}

void TestReadingHistory::setMaxEntries_beforeLoad_keepsThatManyOfTheFile()
{
    // Set before loading (the window: from the settings), so that the file's
    // entries past the default are kept.
    QVERIFY(QDir().mkpath(QFileInfo(HistoryFile()).absolutePath()));
    QJsonArray entries;
    for (int i = 0; i < 300; ++i) {
        entries.append(EntryJson(QStringLiteral("D:/%1").arg(i), QStringLiteral("1.jpg"), 0, 10));
    }
    WriteFile(HistoryFile(), HistoryJson(entries));

    ReadingHistory history(HistoryFile());
    history.SetMaxEntries(500);
    history.Load();
    QCOMPARE(history.GetEntries().size(), 300);

    // Fewer: kept all the same, until the limit changes (docs/milestones/
    // M31-bug-fixes.md; load_moreThanTheLimit_keptUntilTheLimitChanges()).
    ReadingHistory fewer(HistoryFile());
    fewer.SetMaxEntries(20);
    fewer.Load();
    QCOMPARE(fewer.GetEntries().size(), 300);
    QVERIFY(!fewer.IsSavePending());  // the file as it was until a change
}

void TestReadingHistory::remove_locations_areGoneAndWrittenAtOnce()
{
    // The whole history's Delete (docs/milestones/M30-startup-history.md,
    // 設計重點 3.3): several at once, as Clear() writes at once.
    ReadingHistory history(HistoryFile());
    history.Load();
    for (int i = 1; i <= 4; ++i) {
        history.Update(Book(QStringLiteral("第%1卷").arg(i)), QStringLiteral("001.jpg"), 0, 20);
    }
    QVERIFY(history.Save());
    QSignalSpy changed(&history, &ReadingHistory::Changed);

    history.Remove({Book(QStringLiteral("第2卷")), Book(QStringLiteral("第4卷")),
                    Book(QStringLiteral("第9卷"))});  // not listed: nothing

    QCOMPARE(changed.count(), 1);
    QCOMPARE(history.GetEntries().size(), 2);
    QCOMPARE(history.GetEntries()[0].location, Book(QStringLiteral("第3卷")));
    QCOMPARE(history.GetEntries()[1].location, Book(QStringLiteral("第1卷")));
    QVERIFY(!history.IsSavePending());
    ReadingHistory again(HistoryFile());
    again.Load();
    QCOMPARE(again.GetEntries().size(), 2);
}

void TestReadingHistory::remove_noneListed_changesNothing()
{
    ReadingHistory history(HistoryFile());
    history.Load();
    history.Update(Book(QStringLiteral("第1卷")), QStringLiteral("001.jpg"), 0, 20);
    QSignalSpy changed(&history, &ReadingHistory::Changed);

    history.Remove({Book(QStringLiteral("第9卷"))});
    history.Remove({});

    QCOMPARE(changed.count(), 0);
    QCOMPARE(history.GetEntries().size(), 1);
}

void TestReadingHistory::load_laterMajorVersion_readButNotWrittenBack()
{
    // A later version may keep what this one does not know: read, but not
    // written back (docs/milestones/M31-bug-fixes.md).
    QVERIFY(QDir().mkpath(QFileInfo(HistoryFile()).absolutePath()));
    QJsonArray entries;
    for (int i = 0; i < 3; ++i) {
        entries.append(EntryJson(QStringLiteral("D:/%1").arg(i), QStringLiteral("1.jpg"), 0, 10));
    }
    const QByteArray bytes =
        QJsonDocument(QJsonObject{{QStringLiteral("version"), QStringLiteral("2.0")},
                                  {QStringLiteral("entries"), entries},
                                  {QStringLiteral("later"), true}})
            .toJson();
    WriteFile(HistoryFile(), bytes);
    ReadingHistory history(HistoryFile());
    const ReadingHistory::LoadResult result = history.Load();
    QVERIFY(result.later_version);
    QVERIFY(history.IsSaveRefused());
    QCOMPARE(history.GetEntries().size(), 3);
    history.Update(VfsPath{QStringLiteral("D:/new"), QString()}, QStringLiteral("1.jpg"), 0, 10);
    QVERIFY(!history.Save());
    QCOMPARE(ReadFile(HistoryFile()), bytes);
}

void TestReadingHistory::save_firstOfTheSession_keepsTheFileBeforeAsBak()
{
    // One copy back: the file as it was before this run wrote it (docs/
    // milestones/M31-bug-fixes.md).
    QVERIFY(QDir().mkpath(QFileInfo(HistoryFile()).absolutePath()));
    const QByteArray before =
        HistoryJson(QJsonArray{EntryJson(QStringLiteral("D:/a"), QStringLiteral("1.jpg"), 0, 10)});
    WriteFile(HistoryFile(), before);
    ReadingHistory history(HistoryFile());
    history.Load();
    history.Update(VfsPath{QStringLiteral("D:/b"), QString()}, QStringLiteral("1.jpg"), 0, 10);
    QVERIFY(history.Save());
    QCOMPARE(ReadFile(HistoryFile() + QStringLiteral(".bak")), before);
    history.Update(VfsPath{QStringLiteral("D:/c"), QString()}, QStringLiteral("1.jpg"), 0, 10);
    QVERIFY(history.Save());
    QCOMPARE(ReadFile(HistoryFile() + QStringLiteral(".bak")), before);  // still the one before
}

void TestReadingHistory::save_fileUnreadableAtTheStart_theBakOfTheRunBeforeKept_data()
{
    QTest::addColumn<bool>("damaged");
    QTest::newRow("damaged") << true;  // moved away when loaded
    QTest::newRow("gone") << false;
}

void TestReadingHistory::save_fileUnreadableAtTheStart_theBakOfTheRunBeforeKept()
{
    // The file could not be read as this run started: the .bak the run
    // before left is the only good copy, kept through this run's saves
    // (docs/milestones/M33.5-bug-fixes.md).
    QFETCH(bool, damaged);
    QVERIFY(QDir().mkpath(QFileInfo(HistoryFile()).absolutePath()));
    const QByteArray good =
        HistoryJson(QJsonArray{EntryJson(QStringLiteral("D:/a"), QStringLiteral("5.jpg"), 4, 10),
                               EntryJson(QStringLiteral("D:/b"), QStringLiteral("8.jpg"), 7, 10)});
    WriteFile(HistoryFile() + QStringLiteral(".bak"), good);
    if (damaged) {
        WriteFile(HistoryFile(), "{ not json");
    }
    ReadingHistory history(HistoryFile());
    history.Load();
    history.Update(VfsPath{QStringLiteral("D:/c"), QString()}, QStringLiteral("1.jpg"), 0, 10);
    QVERIFY(history.Save());
    QCOMPARE(ReadFile(HistoryFile() + QStringLiteral(".bak")), good);
    history.Update(VfsPath{QStringLiteral("D:/d"), QString()}, QStringLiteral("1.jpg"), 0, 10);
    QVERIFY(history.Save());
    QCOMPARE(ReadFile(HistoryFile() + QStringLiteral(".bak")), good);
}

void TestReadingHistory::load_moreThanTheLimit_keptUntilTheLimitChanges()
{
    // As many as the largest limit kept when loaded: with the settings not
    // read (the default limit), a page turned would drop the rest (docs/
    // milestones/M31-bug-fixes.md). The limit changed drops them.
    QVERIFY(QDir().mkpath(QFileInfo(HistoryFile()).absolutePath()));
    QJsonArray entries;
    for (int i = 0; i < 300; ++i) {
        entries.append(EntryJson(QStringLiteral("D:/%1").arg(i), QStringLiteral("1.jpg"), 0, 10));
    }
    WriteFile(HistoryFile(), HistoryJson(entries));
    ReadingHistory history(HistoryFile());
    history.Load();  // the default, 200
    QCOMPARE(history.GetEntries().size(), 300);
    history.Update(VfsPath{QStringLiteral("D:/new"), QString()}, QStringLiteral("1.jpg"), 0, 10);
    QCOMPARE(history.GetEntries().size(), 300);  // the oldest dropped
    QCOMPARE(history.GetEntries().first().location.host, QStringLiteral("D:/new"));
    history.SetMaxEntries(ReadingHistory::kDefaultMaxEntries);  // the same: nothing changes
    QCOMPARE(history.GetEntries().size(), 300);
    history.SetMaxEntries(100);
    QCOMPARE(history.GetEntries().size(), 100);
}

void TestReadingHistory::clearAndRemove_afterLoadingPastTheLimit_theLimitAgain()
{
    // Those loaded past the limit are kept, not more than them: cleared, the
    // limit again; removed, no more than are left (code review: the history
    // grew back to the number loaded).
    QVERIFY(QDir().mkpath(QFileInfo(HistoryFile()).absolutePath()));
    QJsonArray entries;
    for (int i = 0; i < 300; ++i) {
        entries.append(EntryJson(QStringLiteral("D:/%1").arg(i), QStringLiteral("1.jpg"), 0, 10));
    }
    WriteFile(HistoryFile(), HistoryJson(entries));
    ReadingHistory history(HistoryFile());
    history.Load();  // the default, 200
    history.SetMaxEntries(200);
    QCOMPARE(history.GetEntries().size(), 300);
    history.Remove({VfsPath{QStringLiteral("D:/0"), QString()}});
    QCOMPARE(history.GetEntries().size(), 299);
    for (int i = 0; i < 3; ++i) {
        history.Update(VfsPath{QStringLiteral("D:/new%1").arg(i), QString()},
                       QStringLiteral("1.jpg"), 0, 10);
    }
    QCOMPARE(history.GetEntries().size(), 299);
    history.Clear();
    for (int i = 0; i < 250; ++i) {
        history.Update(VfsPath{QStringLiteral("D:/after%1").arg(i), QString()},
                       QStringLiteral("1.jpg"), 0, 10);
    }
    QCOMPARE(history.GetEntries().size(), 200);
}

void TestReadingHistory::save_cannotWrite_toldOnceUntilWritten()
{
    // Told once, until it is written again (docs/milestones/M31-bug-fixes.md):
    // a folder where the file goes cannot be written.
    ReadingHistory history(HistoryFile());
    history.Load();  // none yet
    QSignalSpy failed(&history, &ReadingHistory::SaveFailed);
    QVERIFY(QDir().mkpath(HistoryFile()));
    history.Update(VfsPath{QStringLiteral("D:/a"), QString()}, QStringLiteral("1.jpg"), 0, 10);
    QVERIFY(!history.Save());
    history.Update(VfsPath{QStringLiteral("D:/b"), QString()}, QStringLiteral("1.jpg"), 0, 10);
    QVERIFY(!history.Save());
    QCOMPARE(failed.count(), 1);
    QVERIFY(QDir().rmdir(HistoryFile()));
    QVERIFY(history.Save());
    QVERIFY(QFile::remove(HistoryFile()));
    QVERIFY(QDir().mkpath(HistoryFile()));
    history.Update(VfsPath{QStringLiteral("D:/c"), QString()}, QStringLiteral("1.jpg"), 0, 10);
    QVERIFY(!history.Save());
    QCOMPARE(failed.count(), 2);
}

void TestReadingHistory::renamePaths_folderRenamed_entriesInItFollow()
{
    // Renamed or moved in Tsuzuku (docs/milestones/M31-bug-fixes.md): the
    // entries at it or in it, by the new path; the others as they are.
    ReadingHistory history(HistoryFile());
    history.Update(VfsPath{QStringLiteral("D:/c/series/vol1"), QString()}, QStringLiteral("1.jpg"),
                   0, 9);
    history.Update(VfsPath{QStringLiteral("D:/c/series/vol2.zip"), QStringLiteral("inner")},
                   QStringLiteral("2.jpg"), 1, 9);
    history.Update(VfsPath{QStringLiteral("D:/c/other"), QString()}, QStringLiteral("3.jpg"), 2, 9);
    QSignalSpy changed(&history, &ReadingHistory::Changed);
    history.RenamePaths(QStringLiteral("D:/c/series"), QStringLiteral("D:/c/系列"));
    QCOMPARE(changed.count(), 1);
    const QList<ReadingHistory::Entry> entries = history.GetEntries();
    QCOMPARE(entries.size(), 3);
    QCOMPARE(entries[0].location, (VfsPath{QStringLiteral("D:/c/other"), QString()}));
    QCOMPARE(entries[1].location,
             (VfsPath{QStringLiteral("D:/c/系列/vol2.zip"), QStringLiteral("inner")}));
    QCOMPARE(entries[2].location, (VfsPath{QStringLiteral("D:/c/系列/vol1"), QString()}));
    // None at it or in it: nothing changed.
    history.RenamePaths(QStringLiteral("D:/elsewhere"), QStringLiteral("D:/else"));
    QCOMPARE(changed.count(), 1);
}

void TestReadingHistory::renamePaths_pageRenamed_itsNameFollows()
{
    // The page seen last renamed: its name too, so that it is opened there.
    ReadingHistory history(HistoryFile());
    history.Update(VfsPath{QStringLiteral("D:/c/vol1"), QString()}, QStringLiteral("003.jpg"), 2,
                   9);
    history.RenamePaths(QStringLiteral("D:/c/vol1/003.jpg"), QStringLiteral("D:/c/vol1/003a.jpg"));
    QCOMPARE(history.GetEntries().first().page_name, QStringLiteral("003a.jpg"));
    QCOMPARE(history.GetEntries().first().location,
             (VfsPath{QStringLiteral("D:/c/vol1"), QString()}));
}

void TestReadingHistory::renamePaths_pageMovedToAnotherFolder_leftAsItWas()
{
    // The page seen last moved to another folder, under another name there
    // (Keep Both): it is no page of the book any more, not renamed in it; a
    // page moved under its own name changes nothing (code review).
    ReadingHistory history(HistoryFile());
    history.Update(VfsPath{QStringLiteral("D:/c/vol1"), QString()}, QStringLiteral("003.jpg"), 2,
                   9);
    QVERIFY(history.Save());
    QSignalSpy changed(&history, &ReadingHistory::Changed);
    history.RenamePaths(QStringLiteral("D:/c/vol1/003.jpg"),
                        QStringLiteral("D:/c/vol2/003 (2).jpg"));
    history.RenamePaths(QStringLiteral("D:/c/vol1/003.jpg"), QStringLiteral("D:/c/vol2/003.jpg"));
    QCOMPARE(history.GetEntries().first().page_name, QStringLiteral("003.jpg"));
    QCOMPARE(changed.count(), 0);
}

void TestReadingHistory::renamePaths_twiceAfterwards_theNewerKept()
{
    // Renamed to the path of another entry (two names swapped, a folder
    // moved where one of the same name was): one entry, the newer.
    ReadingHistory history(HistoryFile());
    history.Update(VfsPath{QStringLiteral("D:/c/a"), QString()}, QStringLiteral("1.jpg"), 0, 9);
    history.Update(VfsPath{QStringLiteral("D:/c/b"), QString()}, QStringLiteral("5.jpg"), 4, 9);
    history.RenamePaths(QStringLiteral("D:/c/a"), QStringLiteral("D:/c/b"));
    QCOMPARE(history.GetEntries().size(), 1);
    QCOMPARE(history.GetEntries().first().page_name, QStringLiteral("5.jpg"));  // the newer
}

}  // namespace tsuzuku

QTEST_GUILESS_MAIN(tsuzuku::TestReadingHistory)
#include "test_ReadingHistory.moc"
