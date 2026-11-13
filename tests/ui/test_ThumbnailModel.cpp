#include <QIcon>
#include <QSignalSpy>
#include <QTest>

#include "ui/ThumbnailModel.h"

namespace tsuzuku {

class TestThumbnailModel : public QObject {
    Q_OBJECT

private slots:
    void initialState_isEmpty();
    void setNodes_providesNamesAndPaths();
    void setNodes_resetsTheModel();
    void decoration_isSystemIconPerKindAndExtension();
    void toolTip_isFullName();
    void getNode_outOfRange_returnsNull();
    void findRow_findsPathOrReturnsMinusOne();
};

namespace {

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

void TestThumbnailModel::initialState_isEmpty()
{
    const ThumbnailModel model;
    QCOMPARE(model.rowCount(), 0);
    QVERIFY(model.GetNodes().isEmpty());
}

void TestThumbnailModel::setNodes_providesNamesAndPaths()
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

void TestThumbnailModel::setNodes_resetsTheModel()
{
    ThumbnailModel model;
    model.SetNodes(SampleNodes());
    QSignalSpy reset(&model, &QAbstractItemModel::modelReset);
    model.SetNodes({Node(QStringLiteral("only.png"), NodeKind::Image)});
    QCOMPARE(reset.count(), 1);
    QCOMPARE(model.rowCount(), 1);
}

void TestThumbnailModel::decoration_isSystemIconPerKindAndExtension()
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

void TestThumbnailModel::toolTip_isFullName()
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

void TestThumbnailModel::findRow_findsPathOrReturnsMinusOne()
{
    ThumbnailModel model;
    model.SetNodes(SampleNodes());
    QCOMPARE(model.FindRow(VfsPath{QStringLiteral("D:/漫畫/001.jpg"), QString()}), 3);
    QCOMPARE(model.FindRow(VfsPath{QStringLiteral("D:/漫畫/999.jpg"), QString()}), -1);
}

}  // namespace tsuzuku

QTEST_MAIN(tsuzuku::TestThumbnailModel)
#include "test_ThumbnailModel.moc"
