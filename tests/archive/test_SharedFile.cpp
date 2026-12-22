#include <QFile>
#include <QTemporaryDir>
#include <QTest>

#include <memory>

#include "archive/SharedFile.h"

namespace tsuzuku {

namespace {

bool WriteFile(const QString& path, const QByteArray& bytes)
{
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size();
}

}  // namespace

// Reading archives so that they can still be renamed, moved and deleted
// (docs/milestones/M9-zip-cbz.md, 實作時的決定 6). That they can, while
// open, is tested with the readers (test_ZipReader, test_ArchiveBackend);
// for the other files (docs/milestones/M29-search-covers-sort.md, 設計重點
// 7), with OpenSharedForReading() here.
class TestSharedFile : public QObject {
    Q_OBJECT

private slots:
    void init();
    void readFileStart_longFile_givesTheFirstBytes();
    void readFileStart_shortFile_givesAllOfIt();
    void readFileStart_missing_isNotFound();
    void openSharedForReading_openFile_canBeRenamedAndIsReadWhole();
    void openSharedForReading_openFile_canBeDeletedAndIsReadWhole();
    void openSharedForReading_missing_isNotFound();

private:
    std::unique_ptr<QTemporaryDir> folder_;
};

void TestSharedFile::init()
{
    folder_ = std::make_unique<QTemporaryDir>();
    QVERIFY(folder_->isValid());
}

void TestSharedFile::readFileStart_longFile_givesTheFirstBytes()
{
    QByteArray bytes;
    for (int i = 0; i < 1000; ++i) {
        bytes.append(char(i % 251));
    }
    const QString path = folder_->filePath(QStringLiteral("第1卷.zip"));
    QVERIFY(WriteFile(path, bytes));
    VfsError error;
    const std::optional<QByteArray> start = ReadFileStart(path, 512, &error);
    QVERIFY(start);
    QCOMPARE(*start, bytes.left(512));
}

void TestSharedFile::readFileStart_shortFile_givesAllOfIt()
{
    const QString path = folder_->filePath(QStringLiteral("short.zip"));
    QVERIFY(WriteFile(path, "PK\x05\x06"));
    VfsError error;
    QCOMPARE(ReadFileStart(path, 512, &error), std::optional(QByteArray("PK\x05\x06")));
}

void TestSharedFile::readFileStart_missing_isNotFound()
{
    VfsError error;
    QVERIFY(!ReadFileStart(folder_->filePath(QStringLiteral("missing.zip")), 512, &error));
    QCOMPARE(error.kind, VfsError::Kind::NotFound);
}

void TestSharedFile::openSharedForReading_openFile_canBeRenamedAndIsReadWhole()
{
    const QString path = folder_->filePath(QStringLiteral("001.jpg"));
    QVERIFY(WriteFile(path, "page one"));
    QFile file;
    VfsError error;
    QVERIFY(OpenSharedForReading(file, path, &error));
    QVERIFY(QFile::rename(path, folder_->filePath(QStringLiteral("002.jpg"))));
    QCOMPARE(file.size(), qint64(8));
    QCOMPARE(file.readAll(), QByteArray("page one"));
}

void TestSharedFile::openSharedForReading_openFile_canBeDeletedAndIsReadWhole()
{
    const QString path = folder_->filePath(QStringLiteral("001.jpg"));
    QVERIFY(WriteFile(path, "page one"));
    QFile file;
    VfsError error;
    QVERIFY(OpenSharedForReading(file, path, &error));
    QVERIFY(QFile::remove(path));
    QCOMPARE(file.readAll(), QByteArray("page one"));
    file.close();
    QVERIFY(!QFile::exists(path));
}

void TestSharedFile::openSharedForReading_missing_isNotFound()
{
    QFile file;
    VfsError error;
    QVERIFY(!OpenSharedForReading(file, folder_->filePath(QStringLiteral("missing.jpg")), &error));
    QCOMPARE(error.kind, VfsError::Kind::NotFound);
    QVERIFY(!error.detail.isEmpty());
    QVERIFY(!file.isOpen());
}

}  // namespace tsuzuku

QTEST_GUILESS_MAIN(tsuzuku::TestSharedFile)
#include "test_SharedFile.moc"
