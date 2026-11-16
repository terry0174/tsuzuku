#include <QFileInfo>
#include <QIcon>
#include <QPixmap>
#include <QSignalSpy>
#include <QTest>

#include <memory>

#include "ui/ThumbnailModel.h"

namespace tsuzuku {

class TestThumbnailModel : public QObject {
    Q_OBJECT

private slots:
    void construct_noNodes_isEmpty();
    void setNodes_sampleNodes_providesNamesAndPaths();
    void setNodes_again_resetsTheModel();
    void decoration_sameKindOrExtension_sharesSystemIcon();
    void decoration_programsAndShortcuts_lookedUpPerFile();
    void decoration_ordinaryFile_lookedUpByTypeWithoutTheFile();
    void toolTip_longName_isFullName();
    void getNode_outOfRange_returnsNull();
    void findRow_presentOrAbsentPath_returnsRowOrMinusOne();
};

namespace {

// Records what the model asks for, and makes a new icon each time.
class RecordingIconProvider : public QAbstractFileIconProvider {
public:
    QIcon icon(IconType type) const override
    {
        asked << (type == Folder ? QStringLiteral("folder") : QStringLiteral("other"));
        return MakeIcon();
    }
    QIcon icon(const QFileInfo& info) const override
    {
        asked << info.filePath();
        return MakeIcon();
    }

    mutable QStringList asked;

private:
    static QIcon MakeIcon()
    {
        QPixmap pixmap(16, 16);
        pixmap.fill(Qt::red);
        return QIcon(pixmap);
    }
};

VfsNode Node(const QString& name, NodeKind kind)
{
    VfsNode node;
    node.path = VfsPath{QStringLiteral("D:/漫畫/") + name, QString()};
    node.name = name;
    node.kind = kind;
    return node;
}

QList<VfsNode> SampleNodes()
{
    return {
        Node(QStringLiteral("第1卷"), NodeKind::Folder),
        Node(QStringLiteral("第2卷"), NodeKind::Folder),
        Node(QStringLiteral("第3卷.zip"), NodeKind::Archive),
        Node(QStringLiteral("001.jpg"), NodeKind::Image),
        Node(QStringLiteral("002.JPG"), NodeKind::Image),
        Node(QStringLiteral("readme.txt"), NodeKind::Other),
    };
}

}  // namespace

void TestThumbnailModel::construct_noNodes_isEmpty()
{
    const ThumbnailModel model;
    QCOMPARE(model.rowCount(), 0);
    QVERIFY(model.GetNodes().isEmpty());
}

void TestThumbnailModel::setNodes_sampleNodes_providesNamesAndPaths()
{
    ThumbnailModel model;
    model.SetNodes(SampleNodes());
    QCOMPARE(model.rowCount(), 6);
    const QModelIndex archive = model.index(2);
    QCOMPARE(model.data(archive, Qt::DisplayRole).toString(), QStringLiteral("第3卷.zip"));
    QCOMPARE(model.data(archive, ThumbnailModel::PathRole).value<VfsPath>(),
             (VfsPath{QStringLiteral("D:/漫畫/第3卷.zip"), QString()}));
    QCOMPARE(model.data(archive, ThumbnailModel::KindRole).toInt(), int(NodeKind::Archive));
    QVERIFY(!model.data(QModelIndex(), Qt::DisplayRole).isValid());
}

void TestThumbnailModel::setNodes_again_resetsTheModel()
{
    ThumbnailModel model;
    model.SetNodes(SampleNodes());
    QSignalSpy reset(&model, &QAbstractItemModel::modelReset);
    model.SetNodes({Node(QStringLiteral("only.png"), NodeKind::Image)});
    QCOMPARE(reset.count(), 1);
    QCOMPARE(model.rowCount(), 1);
}

void TestThumbnailModel::decoration_sameKindOrExtension_sharesSystemIcon()
{
    ThumbnailModel model;
    model.SetNodes(SampleNodes());
    const auto icon = [&](int row) {
        return model.data(model.index(row), Qt::DecorationRole).value<QIcon>();
    };
    for (int row = 0; row < model.rowCount(); ++row) {
        QVERIFY2(!icon(row).isNull(), qPrintable(QString::number(row)));
    }
    // Looked up once per kind and extension (ignoring case).
    QCOMPARE(icon(0).cacheKey(), icon(1).cacheKey());
    QCOMPARE(icon(3).cacheKey(), icon(4).cacheKey());
}

void TestThumbnailModel::decoration_programsAndShortcuts_lookedUpPerFile()
{
    // Each program or shortcut has an icon of its own; other files share the
    // icon of their extension.
    auto provider = std::make_unique<RecordingIconProvider>();
    const RecordingIconProvider* recorder = provider.get();
    ThumbnailModel model;
    model.SetIconProvider(std::move(provider));
    model.SetNodes({Node(QStringLiteral("setup.exe"), NodeKind::Other),
                    Node(QStringLiteral("game.EXE"), NodeKind::Other),
                    Node(QStringLiteral("a.lnk"), NodeKind::Other),
                    Node(QStringLiteral("001.jpg"), NodeKind::Image),
                    Node(QStringLiteral("002.JPG"), NodeKind::Image),
                    Node(QStringLiteral("第1卷"), NodeKind::Folder),
                    Node(QStringLiteral("第2卷"), NodeKind::Folder)});
    for (int pass = 0; pass < 2; ++pass) {  // the second pass comes from the cache
        for (int row = 0; row < model.rowCount(); ++row) {
            QVERIFY(!model.data(model.index(row), Qt::DecorationRole).value<QIcon>().isNull());
        }
    }
    QCOMPARE(recorder->asked.size(), 5);
    QCOMPARE(recorder->asked.mid(0, 3),
             (QStringList{QStringLiteral("D:/漫畫/setup.exe"), QStringLiteral("D:/漫畫/game.EXE"),
                          QStringLiteral("D:/漫畫/a.lnk")}));
    QCOMPARE(QFileInfo(recorder->asked[3]).suffix(), QStringLiteral("jpg"));  // by type, see below
    QCOMPARE(recorder->asked[4], QStringLiteral("folder"));
}

void TestThumbnailModel::decoration_ordinaryFile_lookedUpByTypeWithoutTheFile()
{
    // A real file may get the marks that version control or cloud storage
    // add to icons (TortoiseGit, OneDrive), which are drawn at the wrong
    // size when the icon is enlarged; a file name that does not exist gets
    // the plain icon of its type.
    auto provider = std::make_unique<RecordingIconProvider>();
    const RecordingIconProvider* recorder = provider.get();
    ThumbnailModel model;
    model.SetIconProvider(std::move(provider));
    model.SetNodes({Node(QStringLiteral("001.png"), NodeKind::Image),
                    Node(QStringLiteral("readme"), NodeKind::Other)});
    model.data(model.index(0), Qt::DecorationRole);
    model.data(model.index(1), Qt::DecorationRole);

    QCOMPARE(recorder->asked.size(), 2);
    const QFileInfo png(recorder->asked[0]);
    QCOMPARE(png.suffix(), QStringLiteral("png"));
    QVERIFY(png.filePath() != QStringLiteral("D:/漫畫/001.png"));
    QVERIFY(!png.exists());
    const QFileInfo no_extension(recorder->asked[1]);
    QVERIFY(no_extension.suffix().isEmpty());
    QVERIFY(!no_extension.exists());
}

void TestThumbnailModel::toolTip_longName_isFullName()
{
    ThumbnailModel model;
    const QString long_name =
        QStringLiteral("[作者名] とても長いタイトルの漫画 第01巻 (完全版) 特装版.zip");
    model.SetNodes({Node(long_name, NodeKind::Archive)});
    QCOMPARE(model.data(model.index(0), Qt::ToolTipRole).toString(), long_name);
}

void TestThumbnailModel::getNode_outOfRange_returnsNull()
{
    ThumbnailModel model;
    model.SetNodes(SampleNodes());
    QVERIFY(model.GetNode(0) != nullptr);
    QCOMPARE(model.GetNode(0)->name, QStringLiteral("第1卷"));
    QCOMPARE(model.GetNode(-1), nullptr);
    QCOMPARE(model.GetNode(6), nullptr);
}

void TestThumbnailModel::findRow_presentOrAbsentPath_returnsRowOrMinusOne()
{
    ThumbnailModel model;
    model.SetNodes(SampleNodes());
    QCOMPARE(model.FindRow(VfsPath{QStringLiteral("D:/漫畫/001.jpg"), QString()}), 3);
    QCOMPARE(model.FindRow(VfsPath{QStringLiteral("D:/漫畫/999.jpg"), QString()}), -1);
}

}  // namespace tsuzuku

QTEST_MAIN(tsuzuku::TestThumbnailModel)
#include "test_ThumbnailModel.moc"
