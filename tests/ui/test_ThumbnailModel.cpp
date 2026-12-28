#include <QFileInfo>
#include <QIcon>
#include <QPixmap>
#include <QRegularExpression>
#include <QSignalSpy>
#include <QTest>

#include <memory>

#include "../image/TestImages.h"
#include "../vfs/FakeBackend.h"
#include "PlainTextCheck.h"
#include "image/ImageLoader.h"
#include "image/ThumbnailService.h"
#include "ui/ThumbnailModel.h"
#include "utils/TaskScheduler.h"
#include "vfs/Vfs.h"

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
    void decoration_programInArchive_lookedUpByType();
    void toolTip_longName_isFullName();
    void toolTip_nameLikeHtml_shownAsWritten();
    void getNode_outOfRange_returnsNull();
    void findRow_presentOrAbsentPath_returnsRowOrMinusOne();
    void thumbnailState_withoutService_isNone();
    void thumbnailState_beforeItIsMade_isLoading();
    void thumbnail_made_isReadyAndTheRowChanges();
    void thumbnail_folder_isItsCover();
    void thumbnailState_folderWithoutImages_isNoCover();
    void thumbnailState_otherKinds_isNone();
    void thumbnail_archive_isItsCover();
    void thumbnailState_archiveThatCannotBeOpened_isCannotOpen();
    void thumbnailState_onlyInTheCloud_isOnlyInTheCloudAndSaysSo();
    void unsupported_failedOnWhatIsNotSupported_isTrue();
    void tooLarge_failedOnALimit_isTrue();
    void toolTip_brokenImage_saysWhyAndWhatFormat();
    void toolTip_folderWithBrokenCover_namesTheCover();
    void toolTip_warnings_areListed();
    void toolTip_undecodableName_listsItsBytes();
    void toolTip_nameThatCannotBeRead_saysSo();
    void data_hiddenItem_hasTheRoleAndALineInItsTooltip();
    void setNodes_folders_folderRoleAndTheLocationInTheTooltip();
    void setThumbnailBox_otherBox_isLoadingAgainInEveryRow();
    void setCutPaths_marksThoseItems();
    void setLastRead_listedItem_hasItsPageAndALineInItsTooltip();
    void setLastRead_readToTheEnd_markedInPlaceOfThePage();
    void setLastRead_another_movesTheLabel();
    void setLastRead_insideAnItem_isNotShownOnIt();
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

// What the thumbnails come from: test images in an in-memory file system.
class Thumbnails {
public:
    static constexpr int kTimeoutMs = 10000;

    Thumbnails()
    {
        const auto add = [this](const QString& name, const QString& test_image) {
            backend_.AddFile(QStringLiteral("D:/漫畫/") + name, ReadTestImage(test_image));
        };
        add(QStringLiteral("001.jpg"), QStringLiteral("jpeg/baseline.jpg"));
        add(QStringLiteral("broken.jpg"), QStringLiteral("broken/jpeg-corrupt.jpg"));
        add(QStringLiteral("cut.webp"), QStringLiteral("broken/webp-truncated.webp"));
        add(QStringLiteral("heic.jpg"), QStringLiteral("other/heic-header.heic"));
        add(QStringLiteral("大的.png"), QStringLiteral("png/rgb.png"));  // 64 x 48
        add(QStringLiteral("第1卷/001.png"), QStringLiteral("png/rgb.png"));
        add(QStringLiteral("壞的/001.jpg"), QStringLiteral("broken/jpeg-corrupt.jpg"));
        backend_.AddFolder(QStringLiteral("D:/漫畫/第1卷"), {{QStringLiteral("001.png")}});
        backend_.AddFolder(QStringLiteral("D:/漫畫/壞的"), {{QStringLiteral("001.jpg")}});
        backend_.AddFolder(QStringLiteral("D:/漫畫/空的"), {});
        archives_.AddArchiveFolder(VfsPath{QStringLiteral("D:/漫畫/第2卷.zip"), QString()},
                                   {{QStringLiteral("001.png")}});
        archives_.AddFile(VfsPath{QStringLiteral("D:/漫畫/第2卷.zip"), QStringLiteral("001.png")},
                          ReadTestImage(QStringLiteral("png/rgb.png")));
        archives_.SetError(VfsPath{QStringLiteral("D:/漫畫/壞的.zip"), QString()},
                           VfsError::Kind::Corrupt);
        archives_.SetError(VfsPath{QStringLiteral("D:/漫畫/加密.7z"), QString()},
                           VfsError::Kind::Encrypted);
        // Of more entries than are read, for example.
        archives_.SetError(VfsPath{QStringLiteral("D:/漫畫/太多.zip"), QString()},
                           VfsError::Kind::TooLarge);
    }

    ~Thumbnails()
    {
        service_.reset();
        scheduler_.reset();  // waits for the tasks, which use the loader
    }

    ThumbnailService& GetService() { return *service_; }
    void SetOnlyInTheCloud(const QString& path) { backend_.SetOnlyInTheCloud(path); }
    // The pixel limit of the images read (the settings').
    void SetMaxPixels(qint64 max_pixels) { loader_.SetMaxPixels(max_pixels); }

    // Makes the thumbnails of the model's nodes and waits until they are done.
    bool Make(ThumbnailModel& model, QSize box)
    {
        service_->Request(model.GetNodes(), box);
        return QTest::qWaitFor([this] { return service_->GetJobCount() == 0; }, kTimeoutMs);
    }

private:
    FakeBackend backend_;
    FakeBackend archives_;  // the archive backend
    Vfs vfs_{backend_, archives_};
    ImageLoader loader_{vfs_};
    std::unique_ptr<TaskScheduler> scheduler_ = std::make_unique<TaskScheduler>(2);
    std::unique_ptr<ThumbnailService> service_ =
        std::make_unique<ThumbnailService>(vfs_, loader_, *scheduler_);
};

const QSize kBox(32, 32);

int StateOf(const ThumbnailModel& model, int row)
{
    return model.data(model.index(row), ThumbnailModel::ThumbnailStateRole).toInt();
}

QStringList ToolTipLines(const ThumbnailModel& model, int row)
{
    return model.data(model.index(row), Qt::ToolTipRole).toString().split(u'\n');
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

void TestThumbnailModel::setCutPaths_marksThoseItems()
{
    // Cut to be moved and not pasted yet (docs/milestones/M6.5-file-management.md).
    ThumbnailModel model;
    model.SetNodes(SampleNodes());
    QVERIFY(!model.data(model.index(3), ThumbnailModel::CutRole).toBool());
    QSignalSpy changed(&model, &QAbstractItemModel::dataChanged);
    model.SetCutPaths({QStringLiteral("D:/漫畫/001.jpg"), QStringLiteral("D:/漫畫/第1卷")});
    QVERIFY(model.data(model.index(0), ThumbnailModel::CutRole).toBool());   // 第1卷
    QVERIFY(model.data(model.index(3), ThumbnailModel::CutRole).toBool());   // 001.jpg
    QVERIFY(!model.data(model.index(4), ThumbnailModel::CutRole).toBool());  // 002.JPG
    QVERIFY(!changed.isEmpty());
    QVERIFY(changed.last().at(2).value<QList<int>>().contains(ThumbnailModel::CutRole));
    // Still cut when the folder is listed again.
    model.SetNodes(SampleNodes());
    QVERIFY(model.data(model.index(3), ThumbnailModel::CutRole).toBool());
#ifdef Q_OS_WIN
    // Where names differ in case only, they are the same item.
    model.SetCutPaths({QStringLiteral("d:/漫畫/002.jpg")});
    QVERIFY(model.data(model.index(4), ThumbnailModel::CutRole).toBool());
#endif
    model.SetCutPaths({});
    QVERIFY(!model.data(model.index(3), ThumbnailModel::CutRole).toBool());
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

void TestThumbnailModel::decoration_programInArchive_lookedUpByType()
{
    // A program or shortcut in an archive is not a file of its own: the
    // icon of its type, not the archive's.
    auto provider = std::make_unique<RecordingIconProvider>();
    const RecordingIconProvider* recorder = provider.get();
    ThumbnailModel model;
    model.SetIconProvider(std::move(provider));
    VfsNode node = Node(QStringLiteral("setup.exe"), NodeKind::Other);
    node.path = VfsPath{QStringLiteral("D:/漫畫/第1卷.zip"), QStringLiteral("setup.exe")};
    model.SetNodes({node});
    model.data(model.index(0), Qt::DecorationRole);

    QCOMPARE(recorder->asked.size(), 1);
    const QFileInfo asked(recorder->asked[0]);
    QCOMPARE(asked.suffix(), QStringLiteral("exe"));
    QVERIFY(!asked.filePath().startsWith(QStringLiteral("D:/漫畫/第1卷.zip")));
    QVERIFY(!asked.exists());
}

void TestThumbnailModel::toolTip_nameLikeHtml_shownAsWritten()
{
    // A name inside an archive can look like rich text: shown as written
    // (docs/milestones/M31-bug-fixes.md).
    ThumbnailModel model;
    const QString name = QStringLiteral("<b>連載</b> 第01卷.zip");
    model.SetNodes({Node(name, NodeKind::Archive)});
    const QString tip = model.data(model.index(0), Qt::ToolTipRole).toString();
    QVERIFY2(ShowsAsWritten(tip, name), qPrintable(tip));
}

void TestThumbnailModel::toolTip_longName_isFullName()
{
    ThumbnailModel model;
    const QString long_name =
        QStringLiteral("[作者名] とても長いタイトルの漫画 第01巻 (完全版) 特装版.zip");
    model.SetNodes({Node(long_name, NodeKind::Archive)});
    QCOMPARE(model.data(model.index(0), Qt::ToolTipRole).toString(), long_name);
}

// docs/milestones/M29-search-covers-sort.md, 設計重點 6: a hidden item shown.
void TestThumbnailModel::data_hiddenItem_hasTheRoleAndALineInItsTooltip()
{
    ThumbnailModel model;
    VfsNode hidden = Node(QStringLiteral("草稿"), NodeKind::Folder);
    hidden.hidden = true;
    model.SetNodes({Node(QStringLiteral("第1卷"), NodeKind::Folder), hidden});
    QVERIFY(!model.data(model.index(0), ThumbnailModel::HiddenRole).toBool());
    QVERIFY(model.data(model.index(1), ThumbnailModel::HiddenRole).toBool());
    QCOMPARE(model.data(model.index(0), Qt::ToolTipRole).toString(), QStringLiteral("第1卷"));
    QCOMPARE(model.data(model.index(1), Qt::ToolTipRole).toString(),
             QStringLiteral("草稿\nHidden item"));
}

// docs/milestones/M29-search-covers-sort.md, 設計重點 2.4: the results of a
// search of the subfolders say where each item is.
void TestThumbnailModel::setNodes_folders_folderRoleAndTheLocationInTheTooltip()
{
    ThumbnailModel model;
    VfsNode deep = Node(QStringLiteral("特典.jpg"), NodeKind::Image);
    deep.path = VfsPath{QStringLiteral("D:/漫畫/系列/第3卷/附錄/特典.jpg"), QString()};
    model.SetNodes({Node(QStringLiteral("特典集.cbz"), NodeKind::Archive), deep},
                   {QStringLiteral("漫畫"), QStringLiteral("第3卷/附錄")});
    QCOMPARE(model.data(model.index(0), ThumbnailModel::FolderRole).toString(),
             QStringLiteral("漫畫"));
    QCOMPARE(model.data(model.index(1), ThumbnailModel::FolderRole).toString(),
             QStringLiteral("第3卷/附錄"));
    QCOMPARE(
        model.data(model.index(1), Qt::ToolTipRole).toString(),
        QStringLiteral("特典.jpg\nLocation: %1")
            .arg(VfsPath{QStringLiteral("D:/漫畫/系列/第3卷/附錄"), QString()}.ToDisplayString()));
    // Not results: no folders, the name alone.
    model.SetNodes({deep});
    QCOMPARE(model.data(model.index(0), ThumbnailModel::FolderRole).toString(), QString());
    QCOMPARE(model.data(model.index(0), Qt::ToolTipRole).toString(), QStringLiteral("特典.jpg"));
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

void TestThumbnailModel::thumbnailState_withoutService_isNone()
{
    // As in M3: the system's icons only.
    ThumbnailModel model;
    model.SetNodes(SampleNodes());
    for (int row = 0; row < model.rowCount(); ++row) {
        QCOMPARE(StateOf(model, row), int(ThumbnailModel::ThumbnailState::None));
        QVERIFY(
            model.data(model.index(row), ThumbnailModel::ThumbnailRole).value<QImage>().isNull());
    }
}

void TestThumbnailModel::thumbnailState_beforeItIsMade_isLoading()
{
    Thumbnails thumbnails;
    ThumbnailModel model;
    model.SetThumbnailService(&thumbnails.GetService());
    model.SetThumbnailBox(kBox);
    model.SetNodes({Node(QStringLiteral("001.jpg"), NodeKind::Image),
                    Node(QStringLiteral("第1卷"), NodeKind::Folder)});
    QCOMPARE(StateOf(model, 0), int(ThumbnailModel::ThumbnailState::Loading));
    QCOMPARE(StateOf(model, 1), int(ThumbnailModel::ThumbnailState::Loading));
}

void TestThumbnailModel::thumbnail_made_isReadyAndTheRowChanges()
{
    Thumbnails thumbnails;
    ThumbnailModel model;
    model.SetThumbnailService(&thumbnails.GetService());
    model.SetThumbnailBox(kBox);
    model.SetNodes({Node(QStringLiteral("readme.txt"), NodeKind::Other),
                    Node(QStringLiteral("001.jpg"), NodeKind::Image)});
    QSignalSpy changed(&model, &QAbstractItemModel::dataChanged);
    QVERIFY(thumbnails.Make(model, kBox));
    QCOMPARE(changed.count(), 1);
    QCOMPARE(changed.first().at(0).toModelIndex(), model.index(1));
    QCOMPARE(changed.first().at(1).toModelIndex(), model.index(1));
    QCOMPARE(StateOf(model, 1), int(ThumbnailModel::ThumbnailState::Ready));
    const QImage image = model.data(model.index(1), ThumbnailModel::ThumbnailRole).value<QImage>();
    QCOMPARE(image.size(), QSize(32, 24));
    QCOMPARE(model.data(model.index(1), Qt::ToolTipRole).toString(), QStringLiteral("001.jpg"));
}

void TestThumbnailModel::thumbnail_folder_isItsCover()
{
    Thumbnails thumbnails;
    ThumbnailModel model;
    model.SetThumbnailService(&thumbnails.GetService());
    model.SetThumbnailBox(kBox);
    model.SetNodes({Node(QStringLiteral("第1卷"), NodeKind::Folder)});
    QVERIFY(thumbnails.Make(model, kBox));
    QCOMPARE(StateOf(model, 0), int(ThumbnailModel::ThumbnailState::Ready));
    QCOMPARE(model.data(model.index(0), ThumbnailModel::ThumbnailRole).value<QImage>().size(),
             QSize(32, 24));
    // The folder's own icon still comes with it, for the corner of the cover.
    QVERIFY(!model.data(model.index(0), Qt::DecorationRole).value<QIcon>().isNull());
}

void TestThumbnailModel::thumbnailState_folderWithoutImages_isNoCover()
{
    Thumbnails thumbnails;
    ThumbnailModel model;
    model.SetThumbnailService(&thumbnails.GetService());
    model.SetThumbnailBox(kBox);
    model.SetNodes({Node(QStringLiteral("空的"), NodeKind::Folder)});
    QVERIFY(thumbnails.Make(model, kBox));
    QCOMPARE(StateOf(model, 0), int(ThumbnailModel::ThumbnailState::NoCover));
    QCOMPARE(model.data(model.index(0), Qt::ToolTipRole).toString(), QStringLiteral("空的"));
}

void TestThumbnailModel::thumbnailState_otherKinds_isNone()
{
    // Other files keep their system icon (archives have covers from M9).
    Thumbnails thumbnails;
    ThumbnailModel model;
    model.SetThumbnailService(&thumbnails.GetService());
    model.SetThumbnailBox(kBox);
    model.SetNodes({Node(QStringLiteral("readme.txt"), NodeKind::Other)});
    QCOMPARE(StateOf(model, 0), int(ThumbnailModel::ThumbnailState::None));
}

void TestThumbnailModel::thumbnail_archive_isItsCover()
{
    Thumbnails thumbnails;
    ThumbnailModel model;
    model.SetThumbnailService(&thumbnails.GetService());
    model.SetThumbnailBox(kBox);
    model.SetNodes({Node(QStringLiteral("第2卷.zip"), NodeKind::Archive)});
    QCOMPARE(StateOf(model, 0), int(ThumbnailModel::ThumbnailState::Loading));
    QVERIFY(thumbnails.Make(model, kBox));
    QCOMPARE(StateOf(model, 0), int(ThumbnailModel::ThumbnailState::Ready));
}

void TestThumbnailModel::thumbnailState_archiveThatCannotBeOpened_isCannotOpen()
{
    Thumbnails thumbnails;
    ThumbnailModel model;
    model.SetThumbnailService(&thumbnails.GetService());
    model.SetThumbnailBox(kBox);
    model.SetNodes({Node(QStringLiteral("壞的.zip"), NodeKind::Archive)});
    QVERIFY(thumbnails.Make(model, kBox));
    QCOMPARE(StateOf(model, 0), int(ThumbnailModel::ThumbnailState::CannotOpen));
    const QString tip = model.data(model.index(0), Qt::ToolTipRole).toString();
    QVERIFY2(tip.startsWith(QStringLiteral("壞的.zip\nCannot open: ")), qPrintable(tip));
}

void TestThumbnailModel::unsupported_failedOnWhatIsNotSupported_isTrue()
{
    // Drawn with an icon of its own, not the error icon (docs/milestones/
    // M17-rar-7z.md, M17-02): an archive that cannot be opened as it is
    // encrypted, an image of a format without a decoder; not a damaged one.
    Thumbnails thumbnails;
    ThumbnailModel model;
    model.SetThumbnailService(&thumbnails.GetService());
    model.SetThumbnailBox(kBox);
    model.SetNodes({Node(QStringLiteral("加密.7z"), NodeKind::Archive),
                    Node(QStringLiteral("壞的.zip"), NodeKind::Archive),
                    Node(QStringLiteral("heic.jpg"), NodeKind::Image),
                    Node(QStringLiteral("broken.jpg"), NodeKind::Image),
                    Node(QStringLiteral("001.jpg"), NodeKind::Image)});
    const auto unsupported = [&model](int row) {
        return model.data(model.index(row), ThumbnailModel::UnsupportedRole).toBool();
    };
    QVERIFY(!unsupported(0));  // not made yet
    QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral("Decode failed")));
    QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral("Decode failed")));
    QVERIFY(thumbnails.Make(model, kBox));
    QCOMPARE(StateOf(model, 0), int(ThumbnailModel::ThumbnailState::CannotOpen));
    QVERIFY(unsupported(0));
    QCOMPARE(StateOf(model, 1), int(ThumbnailModel::ThumbnailState::CannotOpen));
    QVERIFY(!unsupported(1));
    QCOMPARE(StateOf(model, 2), int(ThumbnailModel::ThumbnailState::Failed));
    QVERIFY(unsupported(2));
    QCOMPARE(StateOf(model, 3), int(ThumbnailModel::ThumbnailState::Failed));
    QVERIFY(!unsupported(3));
    QCOMPARE(StateOf(model, 4), int(ThumbnailModel::ThumbnailState::Ready));
    QVERIFY(!unsupported(4));
}

void TestThumbnailModel::tooLarge_failedOnALimit_isTrue()
{
    // Drawn with an icon of its own, not the error icon (docs/milestones/
    // M25-fixes-and-release.md, M25-02): an image of more pixels than the
    // limit, an archive larger than is read; not a damaged archive, one not
    // supported, nor an image that cannot be read.
    Thumbnails thumbnails;
    thumbnails.SetMaxPixels(64 * 48 - 1);
    ThumbnailModel model;
    model.SetThumbnailService(&thumbnails.GetService());
    model.SetThumbnailBox(kBox);
    model.SetNodes({Node(QStringLiteral("大的.png"), NodeKind::Image),
                    Node(QStringLiteral("太多.zip"), NodeKind::Archive),
                    Node(QStringLiteral("壞的.zip"), NodeKind::Archive),
                    Node(QStringLiteral("加密.7z"), NodeKind::Archive),
                    Node(QStringLiteral("沒有.jpg"), NodeKind::Image)});
    const auto too_large = [&model](int row) {
        return model.data(model.index(row), ThumbnailModel::TooLargeRole).toBool();
    };
    QVERIFY(!too_large(0));  // not made yet
    QVERIFY(thumbnails.Make(model, kBox));
    QCOMPARE(StateOf(model, 0), int(ThumbnailModel::ThumbnailState::Failed));
    QVERIFY(too_large(0));
    QCOMPARE(StateOf(model, 1), int(ThumbnailModel::ThumbnailState::CannotOpen));
    QVERIFY(too_large(1));
    QCOMPARE(StateOf(model, 2), int(ThumbnailModel::ThumbnailState::CannotOpen));
    QVERIFY(!too_large(2));
    QCOMPARE(StateOf(model, 3), int(ThumbnailModel::ThumbnailState::CannotOpen));
    QVERIFY(!too_large(3));
    QCOMPARE(StateOf(model, 4), int(ThumbnailModel::ThumbnailState::Failed));  // not found
    QVERIFY(!too_large(4));
}

void TestThumbnailModel::toolTip_brokenImage_saysWhyAndWhatFormat()
{
    Thumbnails thumbnails;
    ThumbnailModel model;
    model.SetThumbnailService(&thumbnails.GetService());
    model.SetThumbnailBox(kBox);
    model.SetNodes({Node(QStringLiteral("broken.jpg"), NodeKind::Image)});
    QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral("Decode failed")));
    QVERIFY(thumbnails.Make(model, kBox));
    QCOMPARE(StateOf(model, 0), int(ThumbnailModel::ThumbnailState::Failed));
    const QStringList lines = ToolTipLines(model, 0);
    QCOMPARE(lines.size(), 4);
    QCOMPARE(lines[0], QStringLiteral("broken.jpg"));
    QCOMPARE(lines[1], QStringLiteral("Cannot read: Corrupt file"));
    QVERIFY2(lines[2].startsWith(QStringLiteral("JPEG · libjpeg-turbo ")), qPrintable(lines[2]));
    QVERIFY(!lines[3].isEmpty());  // libjpeg-turbo's message
}

void TestThumbnailModel::toolTip_folderWithBrokenCover_namesTheCover()
{
    Thumbnails thumbnails;
    ThumbnailModel model;
    model.SetThumbnailService(&thumbnails.GetService());
    model.SetThumbnailBox(kBox);
    model.SetNodes({Node(QStringLiteral("壞的"), NodeKind::Folder)});
    QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral("Decode failed")));
    QVERIFY(thumbnails.Make(model, kBox));
    // The folder itself is fine: its icon, with the reason in the tooltip.
    QCOMPARE(StateOf(model, 0), int(ThumbnailModel::ThumbnailState::Failed));
    const QStringList lines = ToolTipLines(model, 0);
    QCOMPARE(lines.size(), 4);
    QCOMPARE(lines[0], QStringLiteral("壞的"));
    QCOMPARE(lines[1], QStringLiteral("Cannot read the cover 001.jpg: Corrupt file"));
}

void TestThumbnailModel::toolTip_undecodableName_listsItsBytes()
{
    // A name in an archive that could not be decoded completely: the bytes
    // as stored, and the encoding tried (docs/milestones/M9-zip-cbz.md).
    VfsNode node =
        Node(QString(QChar::ReplacementCharacter) + QStringLiteral(" bad.jpg"), NodeKind::Image);
    node.undecoded_name = QByteArray("\x81 bad.jpg");
    node.name_encoding = QStringLiteral("Shift-JIS");
    ThumbnailModel model;
    model.SetNodes({node});
    const QString tip = model.data(model.index(0), Qt::ToolTipRole).toString();
    QCOMPARE(tip.split(u'\n').value(1),
             QStringLiteral("The name cannot be decoded as Shift-JIS: 81 20 62 61 64 2E 6A 70 67"));
}

void TestThumbnailModel::toolTip_nameThatCannotBeRead_saysSo()
{
    // A name in an archive that could not be read at all: listed by its
    // place (M31.5, ARC-06).
    VfsNode node =
        Node(QString(QChar::ReplacementCharacter) + QStringLiteral(" 2"), NodeKind::Other);
    node.name_unreadable = true;
    ThumbnailModel model;
    model.SetNodes({node});
    const QString tip = model.data(model.index(0), Qt::ToolTipRole).toString();
    QCOMPARE(tip.split(u'\n').value(1),
             QStringLiteral("The name cannot be read: listed by its place in the archive"));
}

void TestThumbnailModel::toolTip_warnings_areListed()
{
    Thumbnails thumbnails;
    ThumbnailModel model;
    model.SetThumbnailService(&thumbnails.GetService());
    model.SetThumbnailBox(kBox);
    model.SetNodes({Node(QStringLiteral("cut.webp"), NodeKind::Image)});
    QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral("Decoded with warnings")));
    QVERIFY(thumbnails.Make(model, kBox));
    QCOMPARE(StateOf(model, 0), int(ThumbnailModel::ThumbnailState::Ready));
    const QStringList lines = ToolTipLines(model, 0);
    QCOMPARE(lines.size(), 3);
    QCOMPARE(lines[0], QStringLiteral("cut.webp"));
    QCOMPARE(lines[1], QStringLiteral("Warnings:"));
    QVERIFY2(lines[2].contains(QLatin1String("truncated")), qPrintable(lines[2]));
}

void TestThumbnailModel::setThumbnailBox_otherBox_isLoadingAgainInEveryRow()
{
    // Another thumbnail size or screen scale: every cell changes.
    Thumbnails thumbnails;
    ThumbnailModel model;
    model.SetThumbnailService(&thumbnails.GetService());
    model.SetThumbnailBox(kBox);
    model.SetNodes({Node(QStringLiteral("001.jpg"), NodeKind::Image),
                    Node(QStringLiteral("第1卷"), NodeKind::Folder),
                    Node(QStringLiteral("readme.txt"), NodeKind::Other)});
    QVERIFY(thumbnails.Make(model, kBox));
    QSignalSpy changed(&model, &QAbstractItemModel::dataChanged);
    model.SetThumbnailBox(QSize(16, 16));
    QCOMPARE(model.GetThumbnailBox(), QSize(16, 16));
    QCOMPARE(changed.count(), 1);
    QCOMPARE(changed.first().at(0).toModelIndex(), model.index(0));
    QCOMPARE(changed.first().at(1).toModelIndex(), model.index(2));
    QCOMPARE(StateOf(model, 0), int(ThumbnailModel::ThumbnailState::Loading));
    model.SetThumbnailBox(QSize(16, 16));  // the same: nothing changes
    QCOMPARE(changed.count(), 1);
}

void TestThumbnailModel::setLastRead_listedItem_hasItsPageAndALineInItsTooltip()
{
    // docs/milestones/M10-progress-diagnostics.md, 縮圖上的標示: the book read
    // last, the first of the reading history, shows the page read to.
    ThumbnailModel model;
    model.SetNodes(SampleNodes());
    QSignalSpy changed(&model, &QAbstractItemModel::dataChanged);

    model.SetLastRead(ReadingHistory::Entry{Node(QStringLiteral("第2卷"), NodeKind::Folder).path,
                                            QStringLiteral("045.jpg"), 44, 180, QDateTime()});

    QCOMPARE(model.data(model.index(1), ThumbnailModel::ReadingRole).toString(),
             QStringLiteral("45 / 180"));
    for (const int row : {0, 2, 3, 4, 5}) {
        QVERIFY(model.data(model.index(row), ThumbnailModel::ReadingRole).toString().isEmpty());
    }
    QCOMPARE(ToolTipLines(model, 1),
             (QStringList{QStringLiteral("第2卷"), QStringLiteral("Last read to page 45 of 180")}));
    QCOMPARE(ToolTipLines(model, 0), QStringList{QStringLiteral("第1卷")});
    QVERIFY(!changed.isEmpty());
    QCOMPARE(changed.last().at(0).value<QModelIndex>().row(), 1);
    QVERIFY(changed.last().at(2).value<QList<int>>().contains(ThumbnailModel::ReadingRole));
    // Listed again: still there.
    model.SetNodes(SampleNodes());
    QCOMPARE(model.data(model.index(1), ThumbnailModel::ReadingRole).toString(),
             QStringLiteral("45 / 180"));
#ifdef Q_OS_WIN
    // Where names differ in case only, it is the same folder.
    model.SetLastRead(ReadingHistory::Entry{VfsPath{QStringLiteral("d:/漫畫/第3卷.ZIP"), QString()},
                                            QStringLiteral("1.jpg"), 0, 10, QDateTime()});
    QCOMPARE(model.data(model.index(2), ThumbnailModel::ReadingRole).toString(),
             QStringLiteral("1 / 10"));
#endif
}

void TestThumbnailModel::setLastRead_readToTheEnd_markedInPlaceOfThePage()
{
    // docs/milestones/M30-startup-history.md, M30-15: the book read last, read
    // to the end: marked so (a check), not with its page; the tooltip says so.
    ThumbnailModel model;
    model.SetNodes(SampleNodes());

    model.SetLastRead(ReadingHistory::Entry{Node(QStringLiteral("第2卷"), NodeKind::Folder).path,
                                            QStringLiteral("180.jpg"), 179, 180, QDateTime(),
                                            ReadingHistory::Mode::Preview, true});

    QVERIFY(model.data(model.index(1), ThumbnailModel::ReadingRole).toString().isEmpty());
    QVERIFY(model.data(model.index(1), ThumbnailModel::ReadToTheEndRole).toBool());
    for (const int row : {0, 2, 3, 4, 5}) {
        QVERIFY(!model.data(model.index(row), ThumbnailModel::ReadToTheEndRole).toBool());
    }
    QCOMPARE(ToolTipLines(model, 1),
             (QStringList{QStringLiteral("第2卷"), QStringLiteral("Read to the end (180 pages)")}));
}

void TestThumbnailModel::setLastRead_another_movesTheLabel()
{
    ThumbnailModel model;
    model.SetNodes(SampleNodes());
    model.SetLastRead(ReadingHistory::Entry{Node(QStringLiteral("第1卷"), NodeKind::Folder).path,
                                            QStringLiteral("001.jpg"), 0, 20, QDateTime()});
    QSignalSpy changed(&model, &QAbstractItemModel::dataChanged);

    model.SetLastRead(
        ReadingHistory::Entry{Node(QStringLiteral("第3卷.zip"), NodeKind::Archive).path,
                              QStringLiteral("020.jpg"), 19, 20, QDateTime()});

    QVERIFY(model.data(model.index(0), ThumbnailModel::ReadingRole).toString().isEmpty());
    QCOMPARE(model.data(model.index(2), ThumbnailModel::ReadingRole).toString(),
             QStringLiteral("20 / 20"));
    QList<int> rows;
    for (const QList<QVariant>& signal : changed) {
        rows << signal.at(0).value<QModelIndex>().row();
    }
    QVERIFY(rows.contains(0) && rows.contains(2));

    model.SetLastRead(std::nullopt);  // the history cleared
    QVERIFY(model.data(model.index(2), ThumbnailModel::ReadingRole).toString().isEmpty());
}

void TestThumbnailModel::setLastRead_insideAnItem_isNotShownOnIt()
{
    // Only the location itself: not the archive (or folder) it is in.
    ThumbnailModel model;
    model.SetNodes(SampleNodes());

    model.SetLastRead(ReadingHistory::Entry{
        VfsPath{Node(QStringLiteral("第3卷.zip"), NodeKind::Archive).path.host,
                QStringLiteral("作品A 第03巻")},
        QStringLiteral("012.jpg"), 11, 200, QDateTime()});

    for (int row = 0; row < model.rowCount(); ++row) {
        QVERIFY(model.data(model.index(row), ThumbnailModel::ReadingRole).toString().isEmpty());
    }
}

void TestThumbnailModel::thumbnailState_onlyInTheCloud_isOnlyInTheCloudAndSaysSo()
{
    // Not read, which would download it (docs/milestones/
    // M25-fixes-and-release.md): not loading, nor failed.
    Thumbnails thumbnails;
    thumbnails.SetOnlyInTheCloud(QStringLiteral("D:/漫畫/001.jpg"));
    ThumbnailModel model;
    model.SetThumbnailService(&thumbnails.GetService());
    model.SetThumbnailBox(kBox);
    model.SetNodes({Node(QStringLiteral("001.jpg"), NodeKind::Image)});
    QVERIFY(thumbnails.Make(model, kBox));
    QCOMPARE(StateOf(model, 0), int(ThumbnailModel::ThumbnailState::OnlyInTheCloud));
    QCOMPARE(ToolTipLines(model, 0),
             (QStringList{QStringLiteral("001.jpg"),
                          QStringLiteral("Only in the cloud: downloaded when opened")}));
}

}  // namespace tsuzuku

QTEST_MAIN(tsuzuku::TestThumbnailModel)
#include "test_ThumbnailModel.moc"
