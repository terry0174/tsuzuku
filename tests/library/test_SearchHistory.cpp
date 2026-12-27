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

#include "library/SearchHistory.h"

namespace tsuzuku {

namespace {

void WriteFile(const QString& path, const QByteArray& data)
{
    QFile file(path);
    QVERIFY2(file.open(QIODevice::WriteOnly), qPrintable(path));
    file.write(data);
}

QByteArray HistoryJson(const QJsonArray& entries)
{
    return QJsonDocument(QJsonObject{{QStringLiteral("version"), QStringLiteral("1.0")},
                                     {QStringLiteral("entries"), entries}})
        .toJson();
}

}  // namespace

// docs/milestones/M29-search-covers-sort.md, 設計重點 2.6.
class TestSearchHistory : public QObject {
    Q_OBJECT

private slots:
    void load_laterMajorVersion_readButNotWrittenBack();
    void init();
    void load_noFile_isEmpty();
    void add_texts_newestFirstEachOnceTrimmed();
    void add_blankOrTheFirstAgain_changesNothing();
    void add_moreThanTheMost_dropsTheOldest();
    void add_replacing_takesItsPlace();
    void save_thenLoad_givesTheSameEntries();
    void add_writtenAfterTheDelay();
    void clear_writtenAtOnce();
    void load_invalidFile_keptAsideAndEmpty();
    void load_entriesNotTexts_skippedWithWarnings();
    void load_moreThanTheMost_keepsTheNewest();
    void setSaveEnabled_off_nothingWritten();

private:
    QString FilePath() const { return dir_->filePath(QStringLiteral("search_history.json")); }

    std::unique_ptr<QTemporaryDir> dir_;
};

void TestSearchHistory::init()
{
    dir_ = std::make_unique<QTemporaryDir>();
    QVERIFY(dir_->isValid());
}

void TestSearchHistory::load_noFile_isEmpty()
{
    SearchHistory history(FilePath());
    const SearchHistory::LoadResult result = history.Load();
    QVERIFY(result.warnings.isEmpty());
    QVERIFY(history.GetEntries().isEmpty());
}

void TestSearchHistory::add_texts_newestFirstEachOnceTrimmed()
{
    SearchHistory history(FilePath());
    QSignalSpy changed(&history, &SearchHistory::Changed);
    history.Add(QStringLiteral("特典"));
    history.Add(QStringLiteral("  001 "));
    history.Add(QStringLiteral("vol 2"));
    history.Add(QStringLiteral("特典 "));  // the same: moves up
    QCOMPARE(history.GetEntries(), (QStringList{"特典", "vol 2", "001"}));
    QCOMPARE(changed.count(), 4);
}

void TestSearchHistory::add_blankOrTheFirstAgain_changesNothing()
{
    SearchHistory history(FilePath());
    history.Add(QStringLiteral("特典"));
    QSignalSpy changed(&history, &SearchHistory::Changed);
    history.Add(QStringLiteral("   "));
    history.Add(QString());
    history.Add(QStringLiteral("特典"));
    QCOMPARE(history.GetEntries(), QStringList{QStringLiteral("特典")});
    QCOMPARE(changed.count(), 0);
    QVERIFY(history.IsSavePending());  // the first Add()
}

void TestSearchHistory::add_moreThanTheMost_dropsTheOldest()
{
    SearchHistory history(FilePath());
    for (int i = 1; i <= SearchHistory::kMaxEntries + 2; ++i) {
        history.Add(QStringLiteral("text %1").arg(i));
    }
    QCOMPARE(history.GetEntries().size(), SearchHistory::kMaxEntries);
    QCOMPARE(history.GetEntries().first(),
             QStringLiteral("text %1").arg(SearchHistory::kMaxEntries + 2));
    QCOMPARE(history.GetEntries().last(), QStringLiteral("text 3"));
}

void TestSearchHistory::add_replacing_takesItsPlace()
{
    // docs/milestones/M29-search-covers-sort.md, M29-06: a text kept as
    // typing paused, then typed on: the longer one in its place.
    SearchHistory history(FilePath());
    history.Load();
    history.Add(QStringLiteral("vol"));
    history.Add(QStringLiteral("特"));
    QSignalSpy changed(&history, &SearchHistory::Changed);
    history.Add(QStringLiteral("特典"), QStringLiteral("特"));
    QCOMPARE(history.GetEntries(), (QStringList{QStringLiteral("特典"), QStringLiteral("vol")}));
    QCOMPARE(changed.count(), 1);
    // What it would replace is not there: added as usual.
    history.Add(QStringLiteral("特典集"), QStringLiteral("x"));
    QCOMPARE(history.GetEntries(), (QStringList{QStringLiteral("特典集"), QStringLiteral("特典"),
                                                QStringLiteral("vol")}));
    // The newest again, replacing another: that one goes.
    history.Add(QStringLiteral("特典集"), QStringLiteral("vol"));
    QCOMPARE(history.GetEntries(), (QStringList{QStringLiteral("特典集"), QStringLiteral("特典")}));
}

void TestSearchHistory::save_thenLoad_givesTheSameEntries()
{
    {
        SearchHistory history(FilePath());
        history.Add(QStringLiteral("001"));
        history.Add(QStringLiteral("特典"));
        QString error;
        QVERIFY2(history.Save(&error), qPrintable(error));
        QVERIFY(!history.IsSavePending());
    }
    SearchHistory again(FilePath());
    QVERIFY(again.Load().warnings.isEmpty());
    QCOMPARE(again.GetEntries(), (QStringList{"特典", "001"}));
}

void TestSearchHistory::add_writtenAfterTheDelay()
{
    SearchHistory history(FilePath());
    history.SetSaveDelay(10);
    QSignalSpy saved(&history, &SearchHistory::Saved);
    history.Add(QStringLiteral("特典"));
    QVERIFY(!QFileInfo::exists(FilePath()));
    QVERIFY(saved.wait());
    SearchHistory read(FilePath());
    read.Load();
    QCOMPARE(read.GetEntries(), QStringList{QStringLiteral("特典")});
}

void TestSearchHistory::clear_writtenAtOnce()
{
    SearchHistory history(FilePath());
    history.Add(QStringLiteral("特典"));
    QVERIFY(history.Save());
    QSignalSpy changed(&history, &SearchHistory::Changed);
    history.Clear();
    QVERIFY(history.GetEntries().isEmpty());
    QCOMPARE(changed.count(), 1);
    QVERIFY(!history.IsSavePending());
    SearchHistory read(FilePath());
    read.Load();
    QVERIFY(read.GetEntries().isEmpty());
    history.Clear();  // empty: nothing
    QCOMPARE(changed.count(), 1);
}

void TestSearchHistory::load_invalidFile_keptAsideAndEmpty()
{
    WriteFile(FilePath(), "{ not json");
    SearchHistory history(FilePath());
    const SearchHistory::LoadResult result = history.Load();
    QVERIFY(!result.backup_file.isEmpty());
    QVERIFY(QFileInfo::exists(result.backup_file));
    QVERIFY(!QFileInfo::exists(FilePath()));
    QCOMPARE(result.warnings.size(), 1);
    QVERIFY(history.GetEntries().isEmpty());
    // Written again from now on.
    history.Add(QStringLiteral("特典"));
    QVERIFY(history.Save());
}

void TestSearchHistory::load_entriesNotTexts_skippedWithWarnings()
{
    WriteFile(FilePath(), HistoryJson(QJsonArray{QStringLiteral("特典"), 3, QStringLiteral("  "),
                                                 QStringLiteral("特典"), QStringLiteral("001")}));
    SearchHistory history(FilePath());
    const SearchHistory::LoadResult result = history.Load();
    QCOMPARE(history.GetEntries(), (QStringList{"特典", "001"}));
    QCOMPARE(result.warnings.size(), 3);
    QVERIFY(result.backup_file.isEmpty());
}

void TestSearchHistory::load_moreThanTheMost_keepsTheNewest()
{
    QJsonArray entries;
    for (int i = 1; i <= SearchHistory::kMaxEntries + 5; ++i) {
        entries.append(QStringLiteral("text %1").arg(i));
    }
    WriteFile(FilePath(), HistoryJson(entries));
    SearchHistory history(FilePath());
    history.Load();
    QCOMPARE(history.GetEntries().size(), SearchHistory::kMaxEntries);
    QCOMPARE(history.GetEntries().first(), QStringLiteral("text 1"));
}

void TestSearchHistory::setSaveEnabled_off_nothingWritten()
{
    {
        SearchHistory history(FilePath());
        history.SetSaveEnabled(false);
        history.Add(QStringLiteral("特典"));
        QVERIFY(!history.IsSavePending());
        QCOMPARE(history.GetEntries(), QStringList{QStringLiteral("特典")});
    }
    QVERIFY(!QFileInfo::exists(FilePath()));
}

void TestSearchHistory::load_laterMajorVersion_readButNotWrittenBack()
{
    // docs/milestones/M31-bug-fixes.md: read, but not written back.
    const QByteArray bytes =
        QJsonDocument(QJsonObject{{QStringLiteral("version"), QStringLiteral("2.0")},
                                  {QStringLiteral("entries"), QJsonArray{QStringLiteral("特典")}}})
            .toJson();
    WriteFile(FilePath(), bytes);
    SearchHistory history(FilePath());
    const SearchHistory::LoadResult result = history.Load();
    QVERIFY(result.later_version);
    QCOMPARE(history.GetEntries(), QStringList{QStringLiteral("特典")});
    history.Add(QStringLiteral("001"));
    QVERIFY(!history.Save());
    QFile file(FilePath());
    QVERIFY(file.open(QIODevice::ReadOnly));
    QCOMPARE(file.readAll(), bytes);
}

}  // namespace tsuzuku

QTEST_GUILESS_MAIN(tsuzuku::TestSearchHistory)
#include "test_SearchHistory.moc"
