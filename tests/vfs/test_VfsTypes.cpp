#include <QDir>
#include <QHash>
#include <QSet>
#include <QTest>

#include "vfs/VfsError.h"
#include "vfs/VfsNode.h"
#include "vfs/VfsPath.h"

namespace tsuzuku {

// Readable values in failure messages; found by QTest through argument-dependent lookup.
// A path outside archives. Macros such as QCOMPARE split their arguments at
// commas inside braces, so the tests use this instead of VfsPath{host, {}}.
VfsPath Host(const QString& host)
{
    return VfsPath{host, QString()};
}

char* toString(const VfsPath& path)
{
    return QTest::toString(QStringLiteral("{%1 | %2}").arg(path.host, path.inner));
}

char* toString(const std::optional<VfsPath>& path)
{
    return path ? toString(*path) : qstrdup("nullopt");
}

class TestVfsTypes : public QObject {
    Q_OBJECT

private slots:
    void getParent_folder_returnsParentFolder();
    void getParent_folderInDriveRoot_returnsDriveRoot();
    void getParent_folderInUnixRoot_returnsUnixRoot();
    void getParent_root_returnsNothing_data();
    void getParent_root_returnsNothing();
    void getParent_folderInUncShare_returnsShare();
    void getParent_insideArchive_returnsParentInArchive();
    void getParent_topOfArchive_returnsArchiveRoot();
    void getParent_archiveRoot_returnsFolderOfArchive();
    void getName_folderAndFile_returnsLastPart();
    void getName_insideArchive_returnsLastInnerPart();
    void getName_root_returnsRoot();
    void toDisplayString_hostOnly_usesNativeSeparators();
    void toDisplayString_withInner_joinsHostAndInner();
    void joinPath_variousBases_addsOneSeparator();
    void renamedPath_itOrInIt_renamedOthersKept();
    void isAtOrIn_itOrInIt();
    void isRootPath_variousPaths_detectsRoots();
    void equality_differentInner_isNotEqual();
    void hash_samePath_isFoundInASet();
    void kindFromFileName_extension_returnsKind_data();
    void kindFromFileName_extension_returnsKind();
    void extensions_everyListedOne_isRecognized();
    void toLogString_accessDenied_mentionsKindPathAndDetail();
    void toLogString_withoutDetail_hasNoParentheses();
    void kindName_everyKind_hasItsOwnName();
};

void TestVfsTypes::hash_samePath_isFoundInASet()
{
    // As a hash key, a path is the same one exactly: the host and the path
    // inside the archive apart (no "a/b" + "" equal to "a" + "b").
    QSet<VfsPath> paths{VfsPath{QStringLiteral("D:/漫畫/第01卷.zip"), QStringLiteral("001.jpg")},
                        VfsPath{QStringLiteral("D:/漫畫"), QString()}};
    QVERIFY(
        paths.contains(VfsPath{QStringLiteral("D:/漫畫/第01卷.zip"), QStringLiteral("001.jpg")}));
    QVERIFY(paths.contains(VfsPath{QStringLiteral("D:/漫畫"), QString()}));
    QVERIFY(!paths.contains(VfsPath{QStringLiteral("D:/漫畫/第01卷.zip/001.jpg"), QString()}));
    QHash<VfsPath, int> rows{{VfsPath{QStringLiteral("D:/a.jpg"), QString()}, 3}};
    QCOMPARE(rows.value(VfsPath{QStringLiteral("D:/a.jpg"), QString()}, -1), 3);
}

void TestVfsTypes::getParent_folder_returnsParentFolder()
{
    const VfsPath path{QStringLiteral("D:/漫畫/作品A"), QString()};
    QCOMPARE(path.GetParent(), std::optional(VfsPath{QStringLiteral("D:/漫畫"), QString()}));
}

void TestVfsTypes::getParent_folderInDriveRoot_returnsDriveRoot()
{
    const VfsPath path{QStringLiteral("D:/漫畫"), QString()};
    QCOMPARE(path.GetParent(), std::optional(VfsPath{QStringLiteral("D:/"), QString()}));
}

void TestVfsTypes::getParent_folderInUnixRoot_returnsUnixRoot()
{
    const VfsPath path{QStringLiteral("/home"), QString()};
    QCOMPARE(path.GetParent(), std::optional(VfsPath{QStringLiteral("/"), QString()}));
}

void TestVfsTypes::getParent_root_returnsNothing_data()
{
    QTest::addColumn<QString>("host");
    QTest::newRow("drive") << QStringLiteral("D:/");
    QTest::newRow("unix") << QStringLiteral("/");
    QTest::newRow("unc share") << QStringLiteral("//server/share");
    QTest::newRow("unc server") << QStringLiteral("//server");
    QTest::newRow("empty") << QString();
}

void TestVfsTypes::getParent_root_returnsNothing()
{
    QFETCH(QString, host);
    QCOMPARE(Host(host).GetParent(), std::nullopt);
}

void TestVfsTypes::getParent_folderInUncShare_returnsShare()
{
    const VfsPath path{QStringLiteral("//server/share/漫畫"), QString()};
    QCOMPARE(path.GetParent(), std::optional(VfsPath{QStringLiteral("//server/share"), QString()}));
}

void TestVfsTypes::getParent_insideArchive_returnsParentInArchive()
{
    const VfsPath path{QStringLiteral("D:/漫畫/第01卷.zip"), QStringLiteral("第1話/001.jpg")};
    QCOMPARE(path.GetParent(),
             std::optional(VfsPath{QStringLiteral("D:/漫畫/第01卷.zip"), QStringLiteral("第1話")}));
}

void TestVfsTypes::getParent_topOfArchive_returnsArchiveRoot()
{
    const VfsPath path{QStringLiteral("D:/漫畫/第01卷.zip"), QStringLiteral("001.jpg")};
    QCOMPARE(path.GetParent(),
             std::optional(VfsPath{QStringLiteral("D:/漫畫/第01卷.zip"), QString()}));
}

void TestVfsTypes::getParent_archiveRoot_returnsFolderOfArchive()
{
    // The parent of an archive (or of its root folder) is the folder it is in.
    const VfsPath path{QStringLiteral("D:/漫畫/第01卷.zip"), QString()};
    QCOMPARE(path.GetParent(), std::optional(VfsPath{QStringLiteral("D:/漫畫"), QString()}));
}

void TestVfsTypes::getName_folderAndFile_returnsLastPart()
{
    QCOMPARE(Host(QStringLiteral("D:/漫畫/作品A")).GetName(), QStringLiteral("作品A"));
    QCOMPARE(Host(QStringLiteral("/home/user/001.jpg")).GetName(), QStringLiteral("001.jpg"));
}

void TestVfsTypes::getName_insideArchive_returnsLastInnerPart()
{
    const VfsPath path{QStringLiteral("D:/漫畫/第01卷.zip"), QStringLiteral("第1話/001.jpg")};
    QCOMPARE(path.GetName(), QStringLiteral("001.jpg"));
}

void TestVfsTypes::getName_root_returnsRoot()
{
    QCOMPARE(Host(QStringLiteral("D:/")).GetName(), QStringLiteral("D:/"));
    QCOMPARE(Host(QStringLiteral("/")).GetName(), QStringLiteral("/"));
}

void TestVfsTypes::toDisplayString_hostOnly_usesNativeSeparators()
{
    const VfsPath path{QStringLiteral("D:/漫畫/作品A"), QString()};
    QCOMPARE(path.ToDisplayString(), QDir::toNativeSeparators(QStringLiteral("D:/漫畫/作品A")));
}

void TestVfsTypes::toDisplayString_withInner_joinsHostAndInner()
{
    const VfsPath path{QStringLiteral("D:/漫畫/第01卷.zip"), QStringLiteral("第1話/001.jpg")};
    QCOMPARE(path.ToDisplayString(),
             QDir::toNativeSeparators(QStringLiteral("D:/漫畫/第01卷.zip/第1話/001.jpg")));
}

void TestVfsTypes::joinPath_variousBases_addsOneSeparator()
{
    QCOMPARE(JoinPath(QStringLiteral("D:/漫畫"), QStringLiteral("作品A")),
             QStringLiteral("D:/漫畫/作品A"));
    QCOMPARE(JoinPath(QStringLiteral("D:/"), QStringLiteral("漫畫")), QStringLiteral("D:/漫畫"));
    QCOMPARE(JoinPath(QStringLiteral("/"), QStringLiteral("home")), QStringLiteral("/home"));
    QCOMPARE(JoinPath(QString(), QStringLiteral("第1話")), QStringLiteral("第1話"));
}

void TestVfsTypes::renamedPath_itOrInIt_renamedOthersKept()
{
    // docs/milestones/M28.5-left-bar.md, 設計重點 9.3: what was renamed, and
    // what is in it (inside an archive too), named as it is now; a name
    // that only starts the same, kept.
    const QString from = QStringLiteral("D:/漫畫/作品A");
    const QString to = QStringLiteral("D:/漫畫/作品甲");
    QCOMPARE(RenamedPath(VfsPath{from, QString()}, from, to), (VfsPath{to, QString()}));
    QCOMPARE(RenamedPath(VfsPath{from + QStringLiteral("/第01卷.zip"), QStringLiteral("第1話")},
                         from, to),
             (VfsPath{to + QStringLiteral("/第01卷.zip"), QStringLiteral("第1話")}));
    QCOMPARE(RenamedPath(VfsPath{QStringLiteral("D:/漫畫/作品AB"), QString()}, from, to),
             (VfsPath{QStringLiteral("D:/漫畫/作品AB"), QString()}));
    QCOMPARE(RenamedPath(VfsPath{QStringLiteral("D:/漫畫"), QString()}, from, to),
             (VfsPath{QStringLiteral("D:/漫畫"), QString()}));
#ifdef Q_OS_WIN
    // Names ignore case on Windows.
    QCOMPARE(RenamedPath(VfsPath{QStringLiteral("d:/漫畫/作品a/x"), QString()}, from, to),
             (VfsPath{to + QStringLiteral("/x"), QString()}));
#endif
}

void TestVfsTypes::isAtOrIn_itOrInIt()
{
    const QString folder = QStringLiteral("D:/漫畫/作品A");
    QVERIFY(IsAtOrIn(VfsPath{folder, QString()}, folder));
    QVERIFY(IsAtOrIn(VfsPath{folder + QStringLiteral("/第01卷.zip"), QStringLiteral("x")}, folder));
    QVERIFY(!IsAtOrIn(VfsPath{QStringLiteral("D:/漫畫/作品AB"), QString()}, folder));
    QVERIFY(!IsAtOrIn(VfsPath{QStringLiteral("D:/漫畫"), QString()}, folder));
    QVERIFY(IsAtOrIn(VfsPath{QStringLiteral("D:/漫畫"), QString()}, QStringLiteral("D:/")));
    QVERIFY(!IsAtOrIn(VfsPath{folder, QString()}, QString()));
}

void TestVfsTypes::isRootPath_variousPaths_detectsRoots()
{
    QVERIFY(IsRootPath(QStringLiteral("D:/")));
    QVERIFY(IsRootPath(QStringLiteral("c:/")));
    QVERIFY(IsRootPath(QStringLiteral("/")));
    QVERIFY(IsRootPath(QStringLiteral("//server/share")));
    QVERIFY(!IsRootPath(QStringLiteral("D:/漫畫")));
    QVERIFY(!IsRootPath(QStringLiteral("/home")));
    QVERIFY(!IsRootPath(QStringLiteral("//server/share/漫畫")));
    QVERIFY(!IsRootPath(QString()));
}

void TestVfsTypes::equality_differentInner_isNotEqual()
{
    const VfsPath archive{QStringLiteral("D:/a.zip"), QString()};
    const VfsPath page{QStringLiteral("D:/a.zip"), QStringLiteral("001.jpg")};
    QVERIFY(archive != page);
    QVERIFY(page == (VfsPath{QStringLiteral("D:/a.zip"), QStringLiteral("001.jpg")}));
}

void TestVfsTypes::kindFromFileName_extension_returnsKind_data()
{
    QTest::addColumn<QString>("name");
    QTest::addColumn<NodeKind>("kind");
    const QStringList images{
        QStringLiteral("001.jpg"), QStringLiteral("001.JPG"),   QStringLiteral("a.jpeg"),
        QStringLiteral("a.jpe"),   QStringLiteral("a.jfif"),    QStringLiteral("a.png"),
        QStringLiteral("a.gif"),   QStringLiteral("a.webp"),    QStringLiteral("a.avif"),
        QStringLiteral("a.jxl"),   QStringLiteral("a.tif"),     QStringLiteral("a.TIFF"),
        QStringLiteral("a.bmp"),   QStringLiteral("第1話.Png"), QStringLiteral("x.y.webp"),
    };
    for (const QString& name : images) {
        QTest::newRow(qPrintable(name)) << name << NodeKind::Image;
    }
    const QStringList archives{
        QStringLiteral("第01卷.zip"), QStringLiteral("a.CBZ"), QStringLiteral("a.rar"),
        QStringLiteral("a.cbr"),      QStringLiteral("a.7z"),  QStringLiteral("a.cb7"),
        QStringLiteral("a.tar"),      QStringLiteral("a.cbt"),
    };
    for (const QString& name : archives) {
        QTest::newRow(qPrintable(name)) << name << NodeKind::Archive;
    }
    const QStringList others{
        QStringLiteral("readme.txt"), QStringLiteral("noextension"), QStringLiteral("a.heic"),
        QStringLiteral("a.tar.gz"),   QStringLiteral("jpg"),         QStringLiteral("a."),
        QStringLiteral(".jpg"),       QStringLiteral("a.jpgx"),
    };
    for (const QString& name : others) {
        QTest::newRow(qPrintable(QStringLiteral("other ") + name)) << name << NodeKind::Other;
    }
}

void TestVfsTypes::kindFromFileName_extension_returnsKind()
{
    QFETCH(QString, name);
    QFETCH(NodeKind, kind);
    QCOMPARE(KindFromFileName(name), kind);
}

void TestVfsTypes::extensions_everyListedOne_isRecognized()
{
    // The Open dialog builds its filter from these lists.
    QVERIFY(ImageExtensions().contains(QStringLiteral("jxl")));
    QVERIFY(ArchiveExtensions().contains(QStringLiteral("cbz")));
    for (const QString& extension : ImageExtensions()) {
        QCOMPARE(KindFromFileName(QStringLiteral("a.") + extension), NodeKind::Image);
        QCOMPARE(extension, extension.toLower());
    }
    for (const QString& extension : ArchiveExtensions()) {
        QCOMPARE(KindFromFileName(QStringLiteral("a.") + extension), NodeKind::Archive);
    }
}

void TestVfsTypes::toLogString_accessDenied_mentionsKindPathAndDetail()
{
    const VfsError error{VfsError::Kind::AccessDenied,
                         VfsPath{QStringLiteral("D:/漫畫/私人"), QString()},
                         QStringLiteral("Access is denied.")};
    QCOMPARE(error.ToLogString(),
             QStringLiteral("Access denied: %1 (Access is denied.)")
                 .arg(QDir::toNativeSeparators(QStringLiteral("D:/漫畫/私人"))));
}

void TestVfsTypes::toLogString_withoutDetail_hasNoParentheses()
{
    const VfsError error{VfsError::Kind::NotFound, VfsPath{QStringLiteral("D:/不存在"), QString()},
                         QString()};
    QCOMPARE(
        error.ToLogString(),
        QStringLiteral("Not found: %1").arg(QDir::toNativeSeparators(QStringLiteral("D:/不存在"))));
}

void TestVfsTypes::kindName_everyKind_hasItsOwnName()
{
    // The names of the log line, also used alone by the decode check tool.
    QSet<QString> names;
    for (int kind = int(VfsError::Kind::NotFound); kind <= int(VfsError::Kind::Other); ++kind) {
        const QString name = VfsError::KindName(VfsError::Kind(kind));
        QVERIFY(!name.isEmpty());
        names.insert(name);
    }
    QCOMPARE(names.size(), int(VfsError::Kind::Other) + 1);
    QCOMPARE(VfsError::KindName(VfsError::Kind::Encrypted), QStringLiteral("Encrypted"));
}

}  // namespace tsuzuku

QTEST_GUILESS_MAIN(tsuzuku::TestVfsTypes)
#include "test_VfsTypes.moc"
