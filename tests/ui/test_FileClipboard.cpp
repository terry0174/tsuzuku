#include <QDir>
#include <QMimeData>
#include <QTest>
#include <QUrl>
#include <QtEndian>

#include <memory>

#include "ui/FileClipboard.h"

namespace tsuzuku {

namespace {

// Explorer's mark of what a paste does, as Qt names the format on Windows:
// a DWORD of DROPEFFECT_ flags.
const QString kDropEffect =
    QStringLiteral("application/x-qt-windows-mime;value=\"Preferred DropEffect\"");
constexpr quint32 kDropEffectCopy = 1;
constexpr quint32 kDropEffectMove = 2;
constexpr quint32 kDropEffectLink = 4;

const QString kGnomeFiles = QStringLiteral("x-special/gnome-copied-files");
const QString kKdeCut = QStringLiteral("application/x-kde-cutselection");

QByteArray DropEffect(quint32 effect)
{
    QByteArray bytes(sizeof(quint32), Qt::Uninitialized);
    qToLittleEndian(effect, bytes.data());
    return bytes;
}

// An absolute path on any system: C:/漫畫/... on Windows, /漫畫/... elsewhere.
QString Root(const QString& path)
{
    return QDir::rootPath() + path;
}

QList<QUrl> Urls(const QStringList& paths)
{
    QList<QUrl> urls;
    for (const QString& path : paths) {
        urls << QUrl::fromLocalFile(path);
    }
    return urls;
}

// GNOME's list: what to do, then a URL for each file, a line each.
QByteArray GnomeFiles(const char* action, const QStringList& paths)
{
    QByteArray list(action);
    for (const QUrl& url : Urls(paths)) {
        list += '\n' + url.toEncoded();
    }
    return list;
}

}  // namespace

class TestFileClipboard : public QObject {
    Q_OBJECT

private slots:
    void makeMimeData_copy_listsTheFilesToCopy();
    void makeMimeData_cut_marksThemToBeMoved();
    void readMimeData_explorerCopy_isACopy();
    void readMimeData_explorerCut_isACut();
    void readMimeData_gnomeCut_isACut();
    void readMimeData_gnomeListAlone_givesTheFiles();
    void readMimeData_kdeCut_isACut();
    void readMimeData_somethingElse_hasNoFiles();
    void readMimeData_webAddresses_areLeftOut();
    void readMimeData_ownData_readsTheSame_data();
    void readMimeData_ownData_readsTheSame();

private:
    const QStringList paths_{Root(QStringLiteral("漫畫/001.jpg")),
                             Root(QStringLiteral("漫畫/第1卷"))};
};

void TestFileClipboard::makeMimeData_copy_listsTheFilesToCopy()
{
    const std::unique_ptr<QMimeData> data(MakeFilesMimeData(paths_, false));
    QCOMPARE(data->urls(), Urls(paths_));
#ifdef Q_OS_WIN
    // As Explorer marks a copy.
    QCOMPARE(data->data(kDropEffect), DropEffect(kDropEffectCopy | kDropEffectLink));
#else
    QCOMPARE(data->data(kGnomeFiles), GnomeFiles("copy", paths_));
    QVERIFY(!data->hasFormat(kKdeCut));
#endif
}

void TestFileClipboard::makeMimeData_cut_marksThemToBeMoved()
{
    const std::unique_ptr<QMimeData> data(MakeFilesMimeData(paths_, true));
    QCOMPARE(data->urls(), Urls(paths_));
#ifdef Q_OS_WIN
    QCOMPARE(data->data(kDropEffect), DropEffect(kDropEffectMove));
#else
    QCOMPARE(data->data(kGnomeFiles), GnomeFiles("cut", paths_));
    QCOMPARE(data->data(kKdeCut), QByteArray("1"));
#endif
}

void TestFileClipboard::readMimeData_explorerCopy_isACopy()
{
    QMimeData data;
    data.setUrls(Urls(paths_));
    data.setData(kDropEffect, DropEffect(kDropEffectCopy | kDropEffectLink));
    const ClipboardFiles files = ReadFilesMimeData(&data);
    QCOMPARE(files.paths, paths_);
    QVERIFY(!files.cut);
}

void TestFileClipboard::readMimeData_explorerCut_isACut()
{
    QMimeData data;
    data.setUrls(Urls(paths_));
    data.setData(kDropEffect, DropEffect(kDropEffectMove));
    const ClipboardFiles files = ReadFilesMimeData(&data);
    QCOMPARE(files.paths, paths_);
    QVERIFY(files.cut);
}

void TestFileClipboard::readMimeData_gnomeCut_isACut()
{
    QMimeData data;
    data.setUrls(Urls(paths_));
    data.setData(kGnomeFiles, GnomeFiles("cut", paths_));
    const ClipboardFiles files = ReadFilesMimeData(&data);
    QCOMPARE(files.paths, paths_);
    QVERIFY(files.cut);
}

void TestFileClipboard::readMimeData_gnomeListAlone_givesTheFiles()
{
    // Older versions of GNOME's file manager give no list of URLs.
    QMimeData data;
    data.setData(kGnomeFiles, GnomeFiles("copy", paths_));
    const ClipboardFiles files = ReadFilesMimeData(&data);
    QCOMPARE(files.paths, paths_);
    QVERIFY(!files.cut);
}

void TestFileClipboard::readMimeData_kdeCut_isACut()
{
    QMimeData data;
    data.setUrls(Urls(paths_));
    data.setData(kKdeCut, QByteArray("1"));
    const ClipboardFiles files = ReadFilesMimeData(&data);
    QCOMPARE(files.paths, paths_);
    QVERIFY(files.cut);
}

void TestFileClipboard::readMimeData_somethingElse_hasNoFiles()
{
    QMimeData text;
    text.setText(QStringLiteral("C:/漫畫/001.jpg"));
    QVERIFY(ReadFilesMimeData(&text).paths.isEmpty());
    QMimeData image;
    image.setData(QStringLiteral("image/png"), QByteArray("\x89PNG"));
    QVERIFY(ReadFilesMimeData(&image).paths.isEmpty());
    QVERIFY(ReadFilesMimeData(nullptr).paths.isEmpty());
}

void TestFileClipboard::readMimeData_webAddresses_areLeftOut()
{
    QMimeData data;
    data.setUrls(
        {QUrl(QStringLiteral("https://example.com/001.jpg")), QUrl::fromLocalFile(paths_[0])});
    QCOMPARE(ReadFilesMimeData(&data).paths, QStringList{paths_[0]});
}

void TestFileClipboard::readMimeData_ownData_readsTheSame_data()
{
    QTest::addColumn<bool>("cut");
    QTest::newRow("copied") << false;
    QTest::newRow("cut") << true;
}

void TestFileClipboard::readMimeData_ownData_readsTheSame()
{
    QFETCH(bool, cut);
    const std::unique_ptr<QMimeData> data(MakeFilesMimeData(paths_, cut));
    const ClipboardFiles files = ReadFilesMimeData(data.get());
    QCOMPARE(files.paths, paths_);
    QCOMPARE(files.cut, cut);
}

}  // namespace tsuzuku

QTEST_GUILESS_MAIN(tsuzuku::TestFileClipboard)
#include "test_FileClipboard.moc"
