#include <QTest>
#include <QTimeZone>

#include "vfs/VfsNode.h"

namespace tsuzuku {

class TestSorting : public QObject {
    Q_OBJECT

private slots:
    void sortNodes_byName_containersFirstThenNaturalOrder();
    void sortNodes_byName_foldersAndArchivesSortedTogether();
    void sortNodes_byModified_oldestFirstTiesByName();
    void sortNodes_bySize_smallestFirstTiesByName();
    void sortNodes_descending_reversesEachGroupContainersStayFirst();
    void sortNodes_descendingByName_isReverseOfAscending();
    void sortNodes_empty_staysEmpty();
    void sortNodes_numbersNotByValue_characterByCharacterContainersFirst();
};

namespace {

QDateTime Day(int day)
{
    return QDateTime(QDate(2026, 1, day), QTime(12, 0), QTimeZone::UTC);
}

VfsNode Node(const QString& name, NodeKind kind, qint64 size = 0, int day = 1)
{
    VfsNode node;
    node.path = VfsPath{QStringLiteral("D:/test/") + name, QString()};
    node.name = name;
    node.kind = kind;
    node.size = size;
    node.modified = Day(day);
    return node;
}

QStringList Names(const QList<VfsNode>& nodes)
{
    QStringList names;
    for (const VfsNode& node : nodes) {
        names << node.name;
    }
    return names;
}

}  // namespace

void TestSorting::sortNodes_byName_containersFirstThenNaturalOrder()
{
    QList<VfsNode> nodes{
        Node(QStringLiteral("10.jpg"), NodeKind::Image),
        Node(QStringLiteral("readme.txt"), NodeKind::Other),
        Node(QStringLiteral("第2卷"), NodeKind::Folder),
        Node(QStringLiteral("2.jpg"), NodeKind::Image),
        Node(QStringLiteral("第10卷"), NodeKind::Folder),
        Node(QStringLiteral("1.jpg"), NodeKind::Image),
        Node(QStringLiteral("第1卷"), NodeKind::Folder),
    };
    SortNodes(nodes, SortOptions{});
    const QStringList expected{
        QStringLiteral("第1卷"),      QStringLiteral("第2卷"), QStringLiteral("第10卷"),
        QStringLiteral("1.jpg"),      QStringLiteral("2.jpg"), QStringLiteral("10.jpg"),
        QStringLiteral("readme.txt"),
    };
    QCOMPARE(Names(nodes), expected);
}

void TestSorting::sortNodes_byName_foldersAndArchivesSortedTogether()
{
    // Volumes may be folders or archives: they are one group, as when moving
    // to the next volume.
    QList<VfsNode> nodes{
        Node(QStringLiteral("第03卷"), NodeKind::Folder),
        Node(QStringLiteral("第02卷.zip"), NodeKind::Archive),
        Node(QStringLiteral("第01卷.zip"), NodeKind::Archive),
        Node(QStringLiteral("cover.jpg"), NodeKind::Image),
    };
    SortNodes(nodes, SortOptions{});
    const QStringList expected{
        QStringLiteral("第01卷.zip"),
        QStringLiteral("第02卷.zip"),
        QStringLiteral("第03卷"),
        QStringLiteral("cover.jpg"),
    };
    QCOMPARE(Names(nodes), expected);
}

void TestSorting::sortNodes_byModified_oldestFirstTiesByName()
{
    QList<VfsNode> nodes{
        Node(QStringLiteral("A.jpg"), NodeKind::Image, 3000, 1),
        Node(QStringLiteral("B.jpg"), NodeKind::Image, 1000, 3),
        Node(QStringLiteral("C.jpg"), NodeKind::Image, 2000, 2),
        Node(QStringLiteral("D.jpg"), NodeKind::Image, 2000, 2),
        Node(QStringLiteral("old"), NodeKind::Folder, 0, 9),
        Node(QStringLiteral("new"), NodeKind::Folder, 0, 1),
    };
    SortNodes(nodes, SortOptions{SortKey::Modified, false});
    const QStringList expected{
        QStringLiteral("new"),   QStringLiteral("old"),   QStringLiteral("A.jpg"),
        QStringLiteral("C.jpg"), QStringLiteral("D.jpg"), QStringLiteral("B.jpg"),
    };
    QCOMPARE(Names(nodes), expected);
}

void TestSorting::sortNodes_bySize_smallestFirstTiesByName()
{
    QList<VfsNode> nodes{
        Node(QStringLiteral("A.jpg"), NodeKind::Image, 3000, 1),
        Node(QStringLiteral("B.jpg"), NodeKind::Image, 1000, 3),
        Node(QStringLiteral("D.jpg"), NodeKind::Image, 2000, 2),
        Node(QStringLiteral("C.jpg"), NodeKind::Image, 2000, 2),
        Node(QStringLiteral("big.zip"), NodeKind::Archive, 9000),
        Node(QStringLiteral("small.zip"), NodeKind::Archive, 10),
    };
    SortNodes(nodes, SortOptions{SortKey::Size, false});
    const QStringList expected{
        QStringLiteral("small.zip"), QStringLiteral("big.zip"), QStringLiteral("B.jpg"),
        QStringLiteral("C.jpg"),     QStringLiteral("D.jpg"),   QStringLiteral("A.jpg"),
    };
    QCOMPARE(Names(nodes), expected);
}

void TestSorting::sortNodes_descending_reversesEachGroupContainersStayFirst()
{
    QList<VfsNode> nodes{
        Node(QStringLiteral("A.jpg"), NodeKind::Image, 3000, 1),
        Node(QStringLiteral("B.jpg"), NodeKind::Image, 1000, 3),
        Node(QStringLiteral("C.jpg"), NodeKind::Image, 2000, 2),
        Node(QStringLiteral("第1卷"), NodeKind::Folder, 0, 1),
        Node(QStringLiteral("第2卷"), NodeKind::Folder, 0, 2),
    };
    SortNodes(nodes, SortOptions{SortKey::Modified, true});
    const QStringList expected{
        QStringLiteral("第2卷"), QStringLiteral("第1卷"), QStringLiteral("B.jpg"),
        QStringLiteral("C.jpg"), QStringLiteral("A.jpg"),
    };
    QCOMPARE(Names(nodes), expected);
}

void TestSorting::sortNodes_descendingByName_isReverseOfAscending()
{
    QList<VfsNode> ascending{
        Node(QStringLiteral("10.jpg"), NodeKind::Image),
        Node(QStringLiteral("2.jpg"), NodeKind::Image),
        Node(QStringLiteral("a.png"), NodeKind::Image),
        Node(QStringLiteral("A.png"), NodeKind::Image),
        Node(QStringLiteral("1.jpg"), NodeKind::Image),
        Node(QStringLiteral("01.jpg"), NodeKind::Image),
    };
    QList<VfsNode> descending = ascending;
    SortNodes(ascending, SortOptions{SortKey::Name, false});
    SortNodes(descending, SortOptions{SortKey::Name, true});
    QStringList reversed = Names(ascending);
    std::reverse(reversed.begin(), reversed.end());
    QCOMPARE(Names(descending), reversed);
}

void TestSorting::sortNodes_empty_staysEmpty()
{
    QList<VfsNode> nodes;
    SortNodes(nodes, SortOptions{});
    QVERIFY(nodes.isEmpty());
}

// viewer.sort.natural off (docs/milestones/M29-search-covers-sort.md, 設計
// 重點 5): the names character by character, folders and archives still
// first.
void TestSorting::sortNodes_numbersNotByValue_characterByCharacterContainersFirst()
{
    QList<VfsNode> nodes{
        Node(QStringLiteral("2.jpg"), NodeKind::Image),
        Node(QStringLiteral("第2卷"), NodeKind::Folder),
        Node(QStringLiteral("10.jpg"), NodeKind::Image),
        Node(QStringLiteral("第10卷"), NodeKind::Folder),
        Node(QStringLiteral("1.jpg"), NodeKind::Image),
    };
    SortNodes(nodes, SortOptions{SortKey::Name, false, false});
    const QStringList expected{QStringLiteral("第10卷"), QStringLiteral("第2卷"),
                               QStringLiteral("1.jpg"), QStringLiteral("10.jpg"),
                               QStringLiteral("2.jpg")};
    QCOMPARE(Names(nodes), expected);
}

}  // namespace tsuzuku

QTEST_GUILESS_MAIN(tsuzuku::TestSorting)
#include "test_Sorting.moc"
