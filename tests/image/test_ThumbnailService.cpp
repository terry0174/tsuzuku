#include <QRegularExpression>
#include <QScopeGuard>
#include <QSemaphore>
#include <QSignalSpy>
#include <QTest>
#include <QThread>
#include <QTimeZone>

#include <algorithm>
#include <memory>

#include "../vfs/FakeBackend.h"
#include "TestImages.h"
#include "image/ImageLoader.h"
#include "image/ThumbnailService.h"
#include "utils/TaskScheduler.h"
#include "vfs/Vfs.h"

namespace tsuzuku {

namespace {

constexpr int kTimeoutMs = 10000;
const QSize kBox(32, 32);
const QString kFolder = QStringLiteral("D:/manga");

using Stage = ThumbnailService::JobStage;

// Holds every decoding thread of a scheduler until released: jobs whose file
// was read wait for decoding.
class DecodeGate {
public:
    explicit DecodeGate(TaskScheduler& scheduler)
        : count_(scheduler.GetThreadCount(TaskScheduler::Lane::Decode)),
          state_(std::make_shared<State>())
    {
        for (int i = 0; i < count_; ++i) {
            scheduler.Submit(TaskScheduler::Lane::Decode, TaskScheduler::Priority::Current,
                             [state = state_](const TaskToken&) {
                                 state->started.release();
                                 state->gate.tryAcquire(1, kTimeoutMs);
                             });
        }
        state_->started.tryAcquire(count_, kTimeoutMs);
    }

    ~DecodeGate() { Release(); }

    void Release()
    {
        if (!released_) {
            released_ = true;
            state_->gate.release(count_);
        }
    }

private:
    // Shared with the tasks held: released, they may still be leaving the
    // semaphore when the gate is gone (M12-R6, as M12 did for
    // test_AnimationPlayer).
    struct State {
        QSemaphore started;
        QSemaphore gate;
    };
    const int count_;
    bool released_ = false;
    std::shared_ptr<State> state_;
};

VfsNode Node(const QString& name, NodeKind kind, int day = 1)
{
    VfsNode node;
    node.path = VfsPath{JoinPath(kFolder, name), QString()};
    node.name = name;
    node.kind = kind;
    node.size = 1000;
    node.modified = QDateTime(QDate(2026, 1, day), QTime(12, 0), QTimeZone::UTC);
    return node;
}

}  // namespace

class TestThumbnailService : public QObject {
    Q_OBJECT

private slots:
    void init();
    void cleanup();
    void request_image_makesAThumbnailThatFitsTheBox();
    void request_image_keepsItsSizeUpright();
    void request_folder_usesItsCover();
    void request_folderWithoutImages_hasNoCover();
    void setNumbersByValue_changed_findsTheCoversAgain();
    void request_folderWithBrokenCover_keepsTheCoversError();
    void request_folderLeftWhileFindingItsCover_stopsTheListing();
    void request_brokenImage_keepsTheError();
    void request_unreadableImage_failsInTheReadStage();
    void request_outOfMemory_madeAgainOnceShownAgain();
    void forgetFailures_tooLarge_madeAgainWhenAsked();
    void forgetFailures_others_keepTheirOrderInTheCache();
    void forgetUnreadable_notFoundOrDenied_madeAgainWhenAsked();
    void forgetUnreadable_archiveThatCouldNotBeRead_madeAgainWhenAsked();
    void forgetFailure_path_madeAgainWhenAsked();
    void request_containerOutOfMemory_madeAgainOnceShownAgain();
    void request_truncatedImage_keepsTheWarnings();
    void request_otherKinds_areIgnored();
    void request_archive_usesItsCover();
    void request_archiveThatCannotBeOpened_failsWithTheReason();
    void request_folderThatCannotBeListed_failsWithTheReason();
    void request_unexpectedException_failsInsteadOfStayingUnfinished();
    void request_done_isNotLoadedAgain();
    void request_signal_arrivesOnTheMainThread();
    void request_newRequest_dropsTheJobsNoLongerWanted();
    void request_newRequest_keepsReadJobsStillWanted();
    void request_newRequest_dropsReadJobsNoLongerWanted();
    void request_eachForItsOwnBox_makesEachForItsBox();
    void request_memoryBudget_decodesWithinIt();
    void forget_jobInProgress_isDroppedAndMadeAgain();
    void find_changedFile_isNotTheOldThumbnail();
    void find_otherBox_isNotTheSameThumbnail();
    void cache_overTheLimit_dropsTheLeastRecentlyUsed();
    void setMaxCacheBytes_smaller_dropsTheLeastRecentlyUsed();
    void getCacheBytes_thumbnailsKept_countsWhatTheyTake();
    void request_cacheFull_keepsTheThumbnailsInView();
    void request_aheadThatWouldNotFit_isNotMade();
    void request_cacheFull_dropsThoseNotAskedForBeforeThoseAhead();
    void request_cacheFull_dropsTheFarthestAheadFirst();
    void setMaxCacheBytes_belowWhatIsInView_keepsItPastTheLimit();
    void forget_nodes_dropsTheirThumbnails();
    void destructor_jobsRunning_dropsTheirResults();
    void check_items_makesTheirThumbnailsAndSaysHowFar();
    void check_requestMeanwhile_doesNotDropTheCheck();
    void check_cacheFull_keepsTheFailuresOnly();
    void cancelCheck_dropsItsJobs();
    void check_manyItems_readsAFewFilesAhead();
    void check_jobTakenOverByARequest_isKeptAndSignalled();
    void cancelCheck_jobTakenOverByARequest_isKept();
    void check_failuresKnownAlready_areSignalledAgain();
    void forget_nodesBeingChecked_areNoLongerWaitedFor();
    void setLowMemory_low_keepsOnlyTheThumbnailsInView();
    void check_lowMemory_keepsNoThumbnailMade();
    void request_lowMemory_thumbnailsScrolledAwayGo();
    // Only in the cloud (docs/milestones/M25-fixes-and-release.md).
    void request_imageOnlyInTheCloud_isNotRead();
    void request_archiveOnlyInTheCloud_isNotOpened();
    void request_folderWhoseCoverIsOnlyInTheCloud_doesNotReadIt();
    void forgetOnlyInTheCloud_downloadedMeanwhile_madeWhenAskedAgain();
    // Held off for a file operation (docs/milestones/M25-fixes-and-release.md,
    // M24-R5).
    void request_archiveHeldOff_keepsNothingAndIsMadeWhenAskedAgain();
    void request_coverReadHeldOff_keepsNothing();

private:
    // Waits until the jobs finish and their results are handed over.
    bool WaitForJobs(ThumbnailService& service);

    std::unique_ptr<FakeBackend> backend_;
    std::unique_ptr<FakeBackend> archives_;  // the archive backend
    std::unique_ptr<Vfs> vfs_;
    std::unique_ptr<ImageLoader> loader_;
    std::unique_ptr<TaskScheduler> scheduler_;
};

void TestThumbnailService::init()
{
    backend_ = std::make_unique<FakeBackend>();
    archives_ = std::make_unique<FakeBackend>();
    vfs_ = std::make_unique<Vfs>(*backend_, *archives_);
    loader_ = std::make_unique<ImageLoader>(*vfs_);
    scheduler_ = std::make_unique<TaskScheduler>(2);
    const auto add = [this](const QString& name, const QString& test_image) {
        backend_->AddFile(JoinPath(kFolder, name), ReadTestImage(test_image));
    };
    add(QStringLiteral("001.jpg"), QStringLiteral("jpeg/baseline.jpg"));
    add(QStringLiteral("002.png"), QStringLiteral("png/rgba.png"));
    add(QStringLiteral("003.jpg"), QStringLiteral("broken/jpeg-corrupt.jpg"));
    add(QStringLiteral("004.webp"), QStringLiteral("broken/webp-truncated.webp"));
    backend_->AddFolder(JoinPath(kFolder, QStringLiteral("Vol 1")),
                        {{QStringLiteral("002.webp"), NodeKind::Image},
                         {QStringLiteral("001.webp"), NodeKind::Image}});
    backend_->AddFile(JoinPath(kFolder, QStringLiteral("Vol 1/001.webp")),
                      ReadTestImage(QStringLiteral("webp/lossy.webp")));
    backend_->AddFolder(JoinPath(kFolder, QStringLiteral("Extras")),
                        {{QStringLiteral("notes.txt"), NodeKind::Other}});
    backend_->AddFolder(JoinPath(kFolder, QStringLiteral("Broken")),
                        {{QStringLiteral("001.jpg"), NodeKind::Image}});
    backend_->AddFile(JoinPath(kFolder, QStringLiteral("Broken/001.jpg")),
                      ReadTestImage(QStringLiteral("broken/jpeg-corrupt.jpg")));
    // Archives: Vol 2.zip with a cover, Broken.zip that cannot be opened.
    const QString volume2 = JoinPath(kFolder, QStringLiteral("Vol 2.zip"));
    archives_->AddArchiveFolder(VfsPath{volume2, QString()}, {{QStringLiteral("001.webp")}});
    archives_->AddFile(VfsPath{volume2, QStringLiteral("001.webp")},
                       ReadTestImage(QStringLiteral("webp/lossy.webp")));
    archives_->SetError(VfsPath{JoinPath(kFolder, QStringLiteral("Broken.zip")), QString()},
                        VfsError::Kind::Corrupt);
}

void TestThumbnailService::cleanup()
{
    // The tasks use the loader and the file system: they finish first.
    scheduler_.reset();
    loader_.reset();
    vfs_.reset();
    archives_.reset();
    backend_.reset();
}

void TestThumbnailService::request_memoryBudget_decodesWithinIt()
{
    // The decoding tasks say what they need (docs/milestones/M18.5-memory.md):
    // with no room for two, the thumbnails decode one at a time.
    scheduler_->SetMemoryBudget(1);
    ThumbnailService service(*vfs_, *loader_, *scheduler_);
    const QList<VfsNode> nodes{Node(QStringLiteral("001.jpg"), NodeKind::Image),
                               Node(QStringLiteral("002.png"), NodeKind::Image),
                               Node(QStringLiteral("Vol 1"), NodeKind::Folder)};
    service.Request(nodes, kBox);
    QVERIFY(WaitForJobs(service));
    qint64 largest = 0;
    LoadOptions options;
    options.fit_within = kBox;
    for (const QString& file : {QStringLiteral("jpeg/baseline.jpg"), QStringLiteral("png/rgba.png"),
                                QStringLiteral("webp/lossy.webp")}) {
        largest = std::max(largest, loader_->EstimateMemory(ReadTestImage(file), options));
    }
    QCOMPARE(scheduler_->GetPeakMemoryInUse(), largest);
    for (const VfsNode& node : nodes) {
        const Thumbnail* thumbnail = service.Find(node, kBox);
        QVERIFY(thumbnail != nullptr);
        QVERIFY(!thumbnail->image.isNull());
    }
}

void TestThumbnailService::check_items_makesTheirThumbnailsAndSaysHowFar()
{
    // For the error list (docs/milestones/M10-progress-diagnostics.md): the
    // items not in view are made too, after them, to find those that fail.
    ThumbnailService service(*vfs_, *loader_, *scheduler_);
    const QList<VfsNode> nodes{Node(QStringLiteral("001.jpg"), NodeKind::Image),
                               Node(QStringLiteral("003.jpg"), NodeKind::Image),
                               Node(QStringLiteral("notes.txt"), NodeKind::Other),
                               Node(QStringLiteral("Broken.zip"), NodeKind::Archive)};
    service.Request({nodes[0]}, kBox);
    QVERIFY(WaitForJobs(service));  // made before: counted at once
    QSignalSpy progress(&service, &ThumbnailService::CheckProgress);
    QSignalSpy changed(&service, &ThumbnailService::ThumbnailChanged);
    QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral("Decode failed")));

    service.Check(nodes, kBox);

    QVERIFY(!progress.isEmpty());
    QCOMPARE(progress.first().at(0).toInt(), 1);
    QCOMPARE(progress.first().at(1).toInt(), 3);  // not the other file
    QVERIFY(service.IsChecking());
    QVERIFY(WaitForJobs(service));
    QCOMPARE(progress.last().at(0).toInt(), 3);
    QCOMPARE(progress.last().at(1).toInt(), 3);
    QVERIFY(!service.IsChecking());
    QVERIFY(service.Find(nodes[1], kBox) != nullptr);
    QVERIFY(service.Find(nodes[1], kBox)->error);
    QVERIFY(service.Find(nodes[3], kBox)->error);
    QCOMPARE(changed.count(), 2);
}

void TestThumbnailService::check_requestMeanwhile_doesNotDropTheCheck()
{
    // Scrolling asks for others: the check goes on.
    ThumbnailService service(*vfs_, *loader_, *scheduler_);
    const QList<VfsNode> nodes{Node(QStringLiteral("001.jpg"), NodeKind::Image),
                               Node(QStringLiteral("002.png"), NodeKind::Image),
                               Node(QStringLiteral("Vol 1"), NodeKind::Folder)};
    QSignalSpy progress(&service, &ThumbnailService::CheckProgress);

    service.Check(nodes, kBox);
    service.Request({nodes[2]}, kBox);
    service.Request({}, kBox);

    QVERIFY(WaitForJobs(service));
    QCOMPARE(progress.last().at(0).toInt(), 3);
    for (const VfsNode& node : nodes) {
        QVERIFY2(service.Find(node, kBox) != nullptr, qPrintable(node.name));
    }
}

void TestThumbnailService::check_cacheFull_keepsTheFailuresOnly()
{
    // What is checked does not push out what is in view: a thumbnail made
    // is kept only where it fits; a failure takes little room, and is kept.
    // Room for a failure (256 bytes), not for a thumbnail made (32 x 24 x 4).
    ThumbnailService service(*vfs_, *loader_, *scheduler_, 1000);
    const QList<VfsNode> nodes{Node(QStringLiteral("001.jpg"), NodeKind::Image),
                               Node(QStringLiteral("003.jpg"), NodeKind::Image)};
    QSignalSpy progress(&service, &ThumbnailService::CheckProgress);
    QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral("Decode failed")));

    service.Check(nodes, kBox);
    QVERIFY(WaitForJobs(service));

    QCOMPARE(progress.last().at(0).toInt(), 2);
    QVERIFY(service.Find(nodes[0], kBox) == nullptr);
    QVERIFY(service.Find(nodes[1], kBox) != nullptr);
}

void TestThumbnailService::setLowMemory_low_keepsOnlyTheThumbnailsInView()
{
    // The system low on memory (MemoryWatch; docs/milestones/
    // M19-linux-cross-platform.md, 系統記憶體不足時): the thumbnails out of
    // view go at once; those in view (the last request) stay, and failures,
    // which take little room.
    ThumbnailService service(*vfs_, *loader_, *scheduler_);
    const VfsNode first = Node(QStringLiteral("001.jpg"), NodeKind::Image);
    const VfsNode broken = Node(QStringLiteral("003.jpg"), NodeKind::Image);
    const VfsNode second = Node(QStringLiteral("002.png"), NodeKind::Image);
    QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral("Decode failed")));
    service.Request({first, broken}, kBox);
    QVERIFY(WaitForJobs(service));
    service.Request({second}, kBox);
    QVERIFY(WaitForJobs(service));

    service.SetLowMemory(true);
    QVERIFY(service.Find(first, kBox) == nullptr);
    QVERIFY(service.Find(broken, kBox) != nullptr);
    QVERIFY(service.Find(second, kBox) != nullptr);
}

void TestThumbnailService::check_lowMemory_keepsNoThumbnailMade()
{
    // While memory is low, a thumbnail a check makes is not kept, as when the
    // cache is full; its failures are. One in view is kept.
    ThumbnailService service(*vfs_, *loader_, *scheduler_);
    service.SetLowMemory(true);
    const QList<VfsNode> nodes{Node(QStringLiteral("001.jpg"), NodeKind::Image),
                               Node(QStringLiteral("003.jpg"), NodeKind::Image)};
    QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral("Decode failed")));
    service.Check(nodes, kBox);
    QVERIFY(WaitForJobs(service));
    QVERIFY(service.Find(nodes[0], kBox) == nullptr);
    QVERIFY(service.Find(nodes[1], kBox) != nullptr);

    service.Request({nodes[0]}, kBox);
    QVERIFY(WaitForJobs(service));
    QVERIFY(service.Find(nodes[0], kBox) != nullptr);
}

void TestThumbnailService::request_lowMemory_thumbnailsScrolledAwayGo()
{
    // While memory is low, not only when it becomes low: scrolling, the
    // thumbnails out of view go at each request, or the cache would grow
    // to its limit (M19's measurement: 4096 MB within 512, out of memory
    // after about 3,600 thumbnails).
    ThumbnailService service(*vfs_, *loader_, *scheduler_);
    service.SetLowMemory(true);
    const VfsNode first = Node(QStringLiteral("001.jpg"), NodeKind::Image);
    const VfsNode second = Node(QStringLiteral("002.png"), NodeKind::Image);
    service.Request({first}, kBox);
    QVERIFY(WaitForJobs(service));
    QVERIFY(service.Find(first, kBox) != nullptr);

    service.Request({second}, kBox);
    QVERIFY(WaitForJobs(service));
    QVERIFY(service.Find(first, kBox) == nullptr);
    QVERIFY(service.Find(second, kBox) != nullptr);
}

void TestThumbnailService::cancelCheck_dropsItsJobs()
{
    backend_->Block(kFolder + QStringLiteral("/Vol 1"));  // the first job waits there
    ThumbnailService service(*vfs_, *loader_, *scheduler_);
    const QList<VfsNode> nodes{Node(QStringLiteral("Vol 1"), NodeKind::Folder),
                               Node(QStringLiteral("001.jpg"), NodeKind::Image),
                               Node(QStringLiteral("002.png"), NodeKind::Image)};
    service.Check(nodes, kBox);
    QVERIFY(service.GetJobCount() > 0);

    service.CancelCheck();

    QCOMPARE(service.GetJobCount(), 0);
    QVERIFY(!service.IsChecking());
    backend_->Unblock(kFolder + QStringLiteral("/Vol 1"));
    QVERIFY(scheduler_->WaitForIdle(10000));
    QCoreApplication::processEvents();
    QVERIFY(service.Find(nodes[1], kBox) == nullptr);
}

void TestThumbnailService::check_manyItems_readsAFewFilesAhead()
{
    // Reading is faster than decoding on an SSD: the files read for the
    // check would pile up in memory waiting to be decoded. Two jobs per
    // thread at a time.
    ThumbnailService service(*vfs_, *loader_, *scheduler_);
    DecodeGate gate(*scheduler_);
    QList<VfsNode> nodes;
    for (int i = 1; i <= 20; ++i) {
        const QString name = QStringLiteral("page%1.jpg").arg(i, 2, 10, QLatin1Char('0'));
        backend_->AddFile(JoinPath(kFolder, name),
                          ReadTestImage(QStringLiteral("jpeg/baseline.jpg")));
        nodes << Node(name, NodeKind::Image);
    }
    QSignalSpy progress(&service, &ThumbnailService::CheckProgress);

    service.Check(nodes, kBox);

    const int threads = scheduler_->GetThreadCount(TaskScheduler::Lane::Read) +
                        scheduler_->GetThreadCount(TaskScheduler::Lane::Decode);
    QCOMPARE(service.GetJobCount(), 2 * threads);
    gate.Release();
    QVERIFY(WaitForJobs(service));
    QCOMPARE(progress.last().at(0).toInt(), 20);
    QCOMPARE(progress.last().at(1).toInt(), 20);
    QVERIFY(!service.IsChecking());
}

void TestThumbnailService::check_jobTakenOverByARequest_isKeptAndSignalled()
{
    // Scrolled to an item being checked: its thumbnail is shown, also when
    // the cache is full (what a check makes would not be kept then).
    ThumbnailService service(*vfs_, *loader_, *scheduler_);
    const VfsNode shown = Node(QStringLiteral("001.jpg"), NodeKind::Image);
    const VfsNode checked = Node(QStringLiteral("005.jpg"), NodeKind::Image);
    backend_->AddFile(checked.path.host, ReadTestImage(QStringLiteral("jpeg/baseline.jpg")));
    service.Request({shown}, kBox);
    QVERIFY(WaitForJobs(service));
    service.SetMaxCacheBytes(service.GetCacheBytes() * 3 / 2);  // room for one
    DecodeGate gate(*scheduler_);
    service.Check({checked}, kBox);
    QTRY_COMPARE_WITH_TIMEOUT(service.GetJobStage(checked, kBox), Stage::Read, kTimeoutMs);
    QSignalSpy changed(&service, &ThumbnailService::ThumbnailChanged);

    service.Request({checked}, kBox);
    gate.Release();

    QVERIFY(WaitForJobs(service));
    QVERIFY(service.Find(checked, kBox) != nullptr);
    QCOMPARE(changed.count(), 1);
}

void TestThumbnailService::cancelCheck_jobTakenOverByARequest_isKept()
{
    // The error list closed: what is in view is still made.
    ThumbnailService service(*vfs_, *loader_, *scheduler_);
    DecodeGate gate(*scheduler_);
    const VfsNode node = Node(QStringLiteral("001.jpg"), NodeKind::Image);
    service.Check({node}, kBox);
    QTRY_COMPARE_WITH_TIMEOUT(service.GetJobStage(node, kBox), Stage::Read, kTimeoutMs);
    service.Request({node}, kBox);

    service.CancelCheck();

    QCOMPARE(service.GetJobCount(), 1);
    gate.Release();
    QVERIFY(WaitForJobs(service));
    QVERIFY(service.Find(node, kBox) != nullptr);
}

void TestThumbnailService::check_failuresKnownAlready_areSignalledAgain()
{
    // Back in a folder checked before: its errors went with the location,
    // and are counted again from what is kept.
    ThumbnailService service(*vfs_, *loader_, *scheduler_);
    const VfsNode broken = Node(QStringLiteral("003.jpg"), NodeKind::Image);
    const VfsNode fine = Node(QStringLiteral("001.jpg"), NodeKind::Image);
    QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral("Decode failed")));
    service.Request({broken, fine}, kBox);
    QVERIFY(WaitForJobs(service));
    QSignalSpy changed(&service, &ThumbnailService::ThumbnailChanged);

    service.Check({broken, fine}, kBox);

    QCOMPARE(changed.count(), 1);
    QCOMPARE(changed.first().first().value<VfsPath>(), broken.path);
    QVERIFY(!service.IsChecking());
}

void TestThumbnailService::forget_nodesBeingChecked_areNoLongerWaitedFor()
{
    // Refreshed while checked: the check does not wait for the jobs dropped;
    // the items are checked again once listed again.
    ThumbnailService service(*vfs_, *loader_, *scheduler_);
    const VfsNode slow = Node(QStringLiteral("Slow"), NodeKind::Folder);
    backend_->AddFolder(slow.path.host, {});
    backend_->Block(slow.path.host);
    const VfsNode fine = Node(QStringLiteral("001.jpg"), NodeKind::Image);
    QSignalSpy progress(&service, &ThumbnailService::CheckProgress);
    service.Check({slow, fine}, kBox);
    QTRY_VERIFY_WITH_TIMEOUT(service.GetJobStage(fine, kBox) == Stage::None, kTimeoutMs);

    service.Forget({slow});

    QVERIFY(!service.IsChecking());
    QCOMPARE(progress.last().at(0).toInt(), 1);
    QCOMPARE(progress.last().at(1).toInt(), 1);
    backend_->Unblock(slow.path.host);
}

bool TestThumbnailService::WaitForJobs(ThumbnailService& service)
{
    return QTest::qWaitFor([&service] { return service.GetJobCount() == 0; }, kTimeoutMs);
}

void TestThumbnailService::request_image_makesAThumbnailThatFitsTheBox()
{
    ThumbnailService service(*vfs_, *loader_, *scheduler_);
    const VfsNode node = Node(QStringLiteral("001.jpg"), NodeKind::Image);
    QSignalSpy changed(&service, &ThumbnailService::ThumbnailChanged);
    QVERIFY(service.Find(node, kBox) == nullptr);
    service.Request({node}, kBox);
    QCOMPARE(service.GetJobCount(), 1);
    QVERIFY(changed.wait(kTimeoutMs));
    QCOMPARE(changed.first().first().value<VfsPath>(), node.path);
    const Thumbnail* thumbnail = service.Find(node, kBox);
    QVERIFY(thumbnail != nullptr);
    QCOMPARE(thumbnail->image.size(), QSize(32, 24));
    QVERIFY(!thumbnail->error.has_value());
    QVERIFY(thumbnail->warnings.isEmpty());
    QCOMPARE(service.GetJobCount(), 0);
}

void TestThumbnailService::request_image_keepsItsSizeUpright()
{
    // The image's own size, not the thumbnail's (the status bar shows it,
    // M7-04): upright, as its EXIF orientation turns it.
    backend_->AddFile(JoinPath(kFolder, QStringLiteral("turned.jpg")),
                      ReadTestImage(QStringLiteral("jpeg/orientation-6.jpg")));  // stored 48×64
    ThumbnailService service(*vfs_, *loader_, *scheduler_);
    const VfsNode image = Node(QStringLiteral("001.jpg"), NodeKind::Image);
    const VfsNode turned = Node(QStringLiteral("turned.jpg"), NodeKind::Image);
    const VfsNode broken = Node(QStringLiteral("003.jpg"), NodeKind::Image);
    QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral("Decode failed")));
    service.Request({image, turned, broken}, kBox);
    QVERIFY(WaitForJobs(service));
    QCOMPARE(service.Find(image, kBox)->image_size, QSize(64, 48));
    QCOMPARE(service.Find(turned, kBox)->image_size, QSize(64, 48));
    QVERIFY(service.Find(broken, kBox)->image_size.isEmpty());
}

void TestThumbnailService::request_folder_usesItsCover()
{
    ThumbnailService service(*vfs_, *loader_, *scheduler_);
    const VfsNode folder = Node(QStringLiteral("Vol 1"), NodeKind::Folder);
    service.Request({folder}, kBox);
    QVERIFY(WaitForJobs(service));
    const Thumbnail* thumbnail = service.Find(folder, kBox);
    QVERIFY(thumbnail != nullptr);
    QCOMPARE(thumbnail->image.size(), QSize(32, 24));
    QCOMPARE(thumbnail->cover, (VfsPath{JoinPath(kFolder, QStringLiteral("Vol 1/001.webp")), {}}));
}

// viewer.sort.natural (docs/milestones/M29-search-covers-sort.md, 設計重點
// 5.3): a cover is the first image by name in the order chosen; the covers
// made in the other order are forgotten, the images' thumbnails kept.
void TestThumbnailService::setNumbersByValue_changed_findsTheCoversAgain()
{
    const QString numbers = JoinPath(kFolder, QStringLiteral("Numbers"));
    backend_->AddFolder(numbers, {{QStringLiteral("2.webp"), NodeKind::Image},
                                  {QStringLiteral("10.webp"), NodeKind::Image}});
    for (const char* name : {"2.webp", "10.webp"}) {
        backend_->AddFile(JoinPath(numbers, QLatin1String(name)),
                          ReadTestImage(QStringLiteral("webp/lossy.webp")));
    }
    ThumbnailService service(*vfs_, *loader_, *scheduler_);
    const VfsNode folder = Node(QStringLiteral("Numbers"), NodeKind::Folder);
    const VfsNode image = Node(QStringLiteral("001.jpg"), NodeKind::Image);
    service.Request({folder, image}, kBox);
    QVERIFY(WaitForJobs(service));
    QVERIFY(service.Find(folder, kBox) != nullptr);
    QCOMPARE(service.Find(folder, kBox)->cover,
             (VfsPath{JoinPath(numbers, QStringLiteral("2.webp")), {}}));

    service.SetNumbersByValue(false);
    QVERIFY(service.Find(folder, kBox) == nullptr);
    QVERIFY(service.Find(image, kBox) != nullptr);
    service.Request({folder}, kBox);
    QVERIFY(WaitForJobs(service));
    QVERIFY(service.Find(folder, kBox) != nullptr);
    QCOMPARE(service.Find(folder, kBox)->cover,
             (VfsPath{JoinPath(numbers, QStringLiteral("10.webp")), {}}));
}

void TestThumbnailService::request_folderWithoutImages_hasNoCover()
{
    ThumbnailService service(*vfs_, *loader_, *scheduler_);
    const VfsNode folder = Node(QStringLiteral("Extras"), NodeKind::Folder);
    service.Request({folder}, kBox);
    QVERIFY(WaitForJobs(service));
    const Thumbnail* thumbnail = service.Find(folder, kBox);
    QVERIFY(thumbnail != nullptr);  // known: no cover
    QVERIFY(thumbnail->image.isNull());
    QVERIFY(!thumbnail->error.has_value());
    QVERIFY(thumbnail->cover.host.isEmpty());
}

void TestThumbnailService::request_folderWithBrokenCover_keepsTheCoversError()
{
    ThumbnailService service(*vfs_, *loader_, *scheduler_);
    const VfsNode folder = Node(QStringLiteral("Broken"), NodeKind::Folder);
    QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral("Decode failed")));
    service.Request({folder}, kBox);
    QVERIFY(WaitForJobs(service));
    const Thumbnail* thumbnail = service.Find(folder, kBox);
    QVERIFY(thumbnail != nullptr);
    QVERIFY(thumbnail->image.isNull());
    QVERIFY(thumbnail->error.has_value());
    QCOMPARE(thumbnail->error->path,
             (VfsPath{JoinPath(kFolder, QStringLiteral("Broken/001.jpg")), {}}));
    QCOMPARE(thumbnail->cover, thumbnail->error->path);
}

void TestThumbnailService::request_folderLeftWhileFindingItsCover_stopsTheListing()
{
    // Its cover looked for in a listing that takes long (M20-R3,
    // docs/milestones/M21-post-1.0-fixes.md: 10,000 items on WSL's /mnt/c):
    // leaving the folder stops it, and the reading thread is free again for
    // the pages.
    ThumbnailService service(*vfs_, *loader_, *scheduler_);
    const QString folder = JoinPath(kFolder, QStringLiteral("Vol 1"));
    backend_->Block(folder);
    // Before the service goes, whatever happens: a listing still blocked
    // would keep the scheduler from finishing.
    const auto unblock = qScopeGuard([this, &folder] { backend_->Unblock(folder); });
    service.Request({Node(QStringLiteral("Vol 1"), NodeKind::Folder)}, kBox);
    QTRY_COMPARE(backend_->GetWaitingListings(), 1);

    service.Request({}, kBox);  // the folder left

    QTRY_COMPARE(backend_->GetStoppedListings(), 1);
    QVERIFY(scheduler_->WaitForIdle(5000));
}

void TestThumbnailService::request_brokenImage_keepsTheError()
{
    ThumbnailService service(*vfs_, *loader_, *scheduler_);
    const VfsNode node = Node(QStringLiteral("003.jpg"), NodeKind::Image);
    QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral("Decode failed")));
    service.Request({node}, kBox);
    QVERIFY(WaitForJobs(service));
    const Thumbnail* thumbnail = service.Find(node, kBox);
    QVERIFY(thumbnail != nullptr);
    QVERIFY(thumbnail->image.isNull());
    QVERIFY(thumbnail->error.has_value());
    QCOMPARE(thumbnail->error->stage, LoadError::Stage::Decode);
    QCOMPARE(thumbnail->error->reason, LoadError::Reason::Corrupt);
    QCOMPARE(thumbnail->error->path, node.path);
}

void TestThumbnailService::request_unreadableImage_failsInTheReadStage()
{
    ThumbnailService service(*vfs_, *loader_, *scheduler_);
    const VfsNode node = Node(QStringLiteral("gone.jpg"), NodeKind::Image);
    QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral("Read failed")));
    service.Request({node}, kBox);
    QVERIFY(WaitForJobs(service));
    const Thumbnail* thumbnail = service.Find(node, kBox);
    QVERIFY(thumbnail != nullptr && thumbnail->error.has_value());
    QCOMPARE(thumbnail->error->stage, LoadError::Stage::Read);
    QCOMPARE(thumbnail->error->reason, LoadError::Reason::ReadFailed);
}

void TestThumbnailService::forgetFailures_tooLarge_madeAgainWhenAsked()
{
    // The pixel limit raised (docs/milestones/M24-core-fixes.md): the
    // thumbnails too large for it are forgotten, the view told, and made
    // when asked for again; other failures stay.
    ThumbnailService service(*vfs_, *loader_, *scheduler_);
    const VfsNode node = Node(QStringLiteral("002.png"), NodeKind::Image);  // 64 × 48
    const VfsNode broken = Node(QStringLiteral("003.jpg"), NodeKind::Image);
    loader_->SetMaxPixels(64 * 48 - 1);
    QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral("Decode failed")));
    service.Request({node, broken}, kBox);
    QVERIFY(WaitForJobs(service));
    const Thumbnail* failed = service.Find(node, kBox);
    QVERIFY(failed != nullptr && failed->error.has_value());
    QCOMPARE(failed->error->reason, LoadError::Reason::TooLarge);
    loader_->SetMaxPixels(ImageLoader::kDefaultMaxPixels);
    QSignalSpy changed(&service, &ThumbnailService::ThumbnailChanged);
    service.ForgetFailures(LoadError::Reason::TooLarge);
    QCOMPARE(changed.count(), 1);
    QCOMPARE(changed.at(0).at(0).value<VfsPath>(), node.path);
    QVERIFY(service.Find(node, kBox) == nullptr);
    QVERIFY(service.Find(broken, kBox) != nullptr);  // damaged: kept
    service.Request({node}, kBox);
    QVERIFY(WaitForJobs(service));
    const Thumbnail* made = service.Find(node, kBox);
    QVERIFY(made != nullptr && !made->image.isNull());
}

void TestThumbnailService::forgetUnreadable_notFoundOrDenied_madeAgainWhenAsked()
{
    // docs/milestones/M29-search-covers-sort.md, M29-13: a file that could
    // not be read then (gone, put back from the Recycle Bin with its size and
    // date): forgotten, the view told, made when asked for again; a damaged
    // image kept.
    ThumbnailService service(*vfs_, *loader_, *scheduler_);
    const VfsNode missing = Node(QStringLiteral("missing.jpg"), NodeKind::Image);
    const VfsNode denied = Node(QStringLiteral("denied.jpg"), NodeKind::Image);
    const VfsNode broken = Node(QStringLiteral("003.jpg"), NodeKind::Image);
    backend_->AddFile(JoinPath(kFolder, QStringLiteral("denied.jpg")),
                      ReadTestImage(QStringLiteral("jpeg/baseline.jpg")));
    backend_->SetReadError(JoinPath(kFolder, QStringLiteral("denied.jpg")),
                           VfsError::Kind::AccessDenied);
    service.Request({missing, denied, broken}, kBox);
    QVERIFY(WaitForJobs(service));
    for (const VfsNode& node : {missing, denied, broken}) {
        const Thumbnail* failed = service.Find(node, kBox);
        QVERIFY(failed != nullptr && failed->error.has_value());
    }
    backend_->AddFile(JoinPath(kFolder, QStringLiteral("missing.jpg")),
                      ReadTestImage(QStringLiteral("jpeg/baseline.jpg")));
    backend_->ClearReadError(JoinPath(kFolder, QStringLiteral("denied.jpg")));
    QSignalSpy changed(&service, &ThumbnailService::ThumbnailChanged);
    service.ForgetUnreadable();
    QCOMPARE(changed.count(), 2);
    QVERIFY(service.Find(missing, kBox) == nullptr);
    QVERIFY(service.Find(denied, kBox) == nullptr);
    QVERIFY(service.Find(broken, kBox) != nullptr);  // damaged: kept
    service.Request({missing, denied}, kBox);
    QVERIFY(WaitForJobs(service));
    for (const VfsNode& node : {missing, denied}) {
        const Thumbnail* made = service.Find(node, kBox);
        QVERIFY(made != nullptr && !made->image.isNull());
    }
}

void TestThumbnailService::forgetUnreadable_archiveThatCouldNotBeRead_madeAgainWhenAsked()
{
    // An archive whose file could not be read then (a network drive that
    // did not answer for a moment): forgotten as the location changes, made
    // again when asked for; the archives no longer keep such failures either
    // (docs/milestones/M33.5-bug-fixes.md). One that cannot be opened is kept.
    ThumbnailService service(*vfs_, *loader_, *scheduler_);
    const QString volume3 = JoinPath(kFolder, QStringLiteral("Vol 3.zip"));
    archives_->AddArchiveFolder(VfsPath{volume3, QString()}, {{QStringLiteral("001.webp")}});
    archives_->AddFile(VfsPath{volume3, QStringLiteral("001.webp")},
                       ReadTestImage(QStringLiteral("webp/lossy.webp")));
    archives_->SetError(VfsPath{volume3, QString()}, VfsError::Kind::Other);
    const VfsNode archive = Node(QStringLiteral("Vol 3.zip"), NodeKind::Archive);
    const VfsNode broken = Node(QStringLiteral("Broken.zip"), NodeKind::Archive);
    service.Request({archive, broken}, kBox);
    QVERIFY(WaitForJobs(service));
    const Thumbnail* failed = service.Find(archive, kBox);
    QVERIFY(failed != nullptr && failed->error && failed->error->read_error);
    QCOMPARE(failed->error->read_error->kind, VfsError::Kind::Other);
    archives_->ClearError(volume3);
    QSignalSpy changed(&service, &ThumbnailService::ThumbnailChanged);
    service.ForgetUnreadable();
    QCOMPARE(changed.count(), 1);
    QVERIFY(service.Find(archive, kBox) == nullptr);
    QVERIFY(service.Find(broken, kBox) != nullptr);  // cannot be opened: kept
    service.Request({archive}, kBox);
    QVERIFY(WaitForJobs(service));
    const Thumbnail* made = service.Find(archive, kBox);
    QVERIFY(made != nullptr && !made->image.isNull());
}

void TestThumbnailService::forgetFailure_path_madeAgainWhenAsked()
{
    // M29-13: its page shown since in a viewer: made again.
    ThumbnailService service(*vfs_, *loader_, *scheduler_);
    const VfsNode missing = Node(QStringLiteral("missing.jpg"), NodeKind::Image);
    const VfsNode broken = Node(QStringLiteral("003.jpg"), NodeKind::Image);
    service.Request({missing, broken}, kBox);
    QVERIFY(WaitForJobs(service));
    QSignalSpy changed(&service, &ThumbnailService::ThumbnailChanged);
    service.ForgetFailure(Node(QStringLiteral("001.jpg"), NodeKind::Image).path);  // none kept
    QCOMPARE(changed.count(), 0);
    backend_->AddFile(JoinPath(kFolder, QStringLiteral("missing.jpg")),
                      ReadTestImage(QStringLiteral("jpeg/baseline.jpg")));
    service.ForgetFailure(missing.path);
    QCOMPARE(changed.count(), 1);
    QVERIFY(service.Find(missing, kBox) == nullptr);
    QVERIFY(service.Find(broken, kBox) != nullptr);
    service.Request({missing}, kBox);
    QVERIFY(WaitForJobs(service));
    const Thumbnail* made = service.Find(missing, kBox);
    QVERIFY(made != nullptr && !made->image.isNull());
}

void TestThumbnailService::forgetFailures_others_keepTheirOrderInTheCache()
{
    // The thumbnails that are not those failures stay in the order they were
    // used in: the least recently used go first (code review: all were
    // looked at, which put them in another order).
    ThumbnailService service(*vfs_, *loader_, *scheduler_);
    QList<VfsNode> nodes;
    for (int i = 0; i < 5; ++i) {
        const QString name = QStringLiteral("same %1.jpg").arg(i);
        backend_->AddFile(JoinPath(kFolder, name),
                          ReadTestImage(QStringLiteral("jpeg/baseline.jpg")));
        nodes.append(Node(name, NodeKind::Image));
        service.Request({nodes.last()}, kBox);  // one after the other: in this order
        QVERIFY(WaitForJobs(service));
    }
    // None in view any more: each may go (one on the screen would stay,
    // docs/milestones/M32-performance-settings.md, IMP 的觀察 1).
    service.Request({}, kBox);
    const qint64 each = service.GetCacheBytes() / 5;
    service.ForgetFailures(LoadError::Reason::TooLarge);
    for (int i = 0; i < 5; ++i) {
        service.SetMaxCacheBytes(service.GetCacheBytes() - each);  // room for one fewer
        QVERIFY2(service.Find(nodes.at(i), kBox) == nullptr, qPrintable(nodes.at(i).name));
    }
}

void TestThumbnailService::request_outOfMemory_madeAgainOnceShownAgain()
{
    // docs/milestones/M18.5-memory.md, 工作項目 6: a failure for memory
    // running out (here an archive's decompressor) is not kept for good: it
    // shows while in view, not tried again at each request, and is made
    // again once in view again, the memory maybe free by then. The others
    // stay: the file is at fault (request_brokenImage_keepsTheError).
    ThumbnailService service(*vfs_, *loader_, *scheduler_);
    const VfsNode node = Node(QStringLiteral("001.jpg"), NodeKind::Image);
    const VfsNode other = Node(QStringLiteral("002.png"), NodeKind::Image);
    backend_->SetReadError(node.path.host, VfsError::Kind::OutOfMemory);
    QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral("Read failed")));
    service.Request({node}, kBox);
    QVERIFY(WaitForJobs(service));
    const Thumbnail* failed = service.Find(node, kBox);
    QVERIFY(failed != nullptr && failed->error.has_value());
    QCOMPARE(failed->error->reason, LoadError::Reason::OutOfMemory);
    // In view still: not tried again.
    service.Request({node}, kBox);
    QVERIFY(WaitForJobs(service));
    QCOMPARE(backend_->GetReadCount(node.path.host), 1);
    // Out of view, then back, the memory free again: made.
    backend_->ClearReadError(node.path.host);
    service.Request({other}, kBox);
    QVERIFY(WaitForJobs(service));
    service.Request({node}, kBox);
    QVERIFY(WaitForJobs(service));
    QCOMPARE(backend_->GetReadCount(node.path.host), 2);
    const Thumbnail* made = service.Find(node, kBox);
    QVERIFY(made != nullptr && !made->image.isNull());
}

void TestThumbnailService::request_containerOutOfMemory_madeAgainOnceShownAgain()
{
    // A folder or an archive listed for its cover, memory running out (an
    // archive's decompressor): as an image's
    // (request_outOfMemory_madeAgainOnceShownAgain), made again once in view
    // again. It was kept as a read failure (M18.5's review).
    ThumbnailService service(*vfs_, *loader_, *scheduler_);
    const VfsNode folder = Node(QStringLiteral("Vol 1"), NodeKind::Folder);
    const VfsNode other = Node(QStringLiteral("002.png"), NodeKind::Image);
    backend_->SetError(folder.path.host, VfsError::Kind::OutOfMemory);
    service.Request({folder}, kBox);
    QVERIFY(WaitForJobs(service));
    const Thumbnail* failed = service.Find(folder, kBox);
    QVERIFY(failed != nullptr && failed->error.has_value());
    QCOMPARE(failed->error->reason, LoadError::Reason::OutOfMemory);
    // In view still: not tried again.
    const int listed = backend_->GetListCount();
    service.Request({folder}, kBox);
    QVERIFY(WaitForJobs(service));
    QCOMPARE(backend_->GetListCount(), listed);
    // Out of view, then back, the memory free again: made.
    backend_->ClearError(folder.path.host);
    service.Request({other}, kBox);
    QVERIFY(WaitForJobs(service));
    service.Request({folder}, kBox);
    QVERIFY(WaitForJobs(service));
    const Thumbnail* made = service.Find(folder, kBox);
    QVERIFY(made != nullptr && !made->image.isNull());
}

void TestThumbnailService::request_truncatedImage_keepsTheWarnings()
{
    ThumbnailService service(*vfs_, *loader_, *scheduler_);
    const VfsNode node = Node(QStringLiteral("004.webp"), NodeKind::Image);
    QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral("Decoded with warnings")));
    service.Request({node}, kBox);
    QVERIFY(WaitForJobs(service));
    const Thumbnail* thumbnail = service.Find(node, kBox);
    QVERIFY(thumbnail != nullptr);
    QVERIFY(!thumbnail->image.isNull());
    QVERIFY(thumbnail->warnings.join(u' ').contains(QLatin1String("truncated")));
}

void TestThumbnailService::request_otherKinds_areIgnored()
{
    // Other files keep their system icon (archives have covers from M9).
    ThumbnailService service(*vfs_, *loader_, *scheduler_);
    service.Request({Node(QStringLiteral("notes.txt"), NodeKind::Other)}, kBox);
    QCOMPARE(service.GetJobCount(), 0);
}

void TestThumbnailService::request_archive_usesItsCover()
{
    ThumbnailService service(*vfs_, *loader_, *scheduler_);
    const VfsNode archive = Node(QStringLiteral("Vol 2.zip"), NodeKind::Archive);
    service.Request({archive}, kBox);
    QVERIFY(WaitForJobs(service));
    const Thumbnail* thumbnail = service.Find(archive, kBox);
    QVERIFY(thumbnail != nullptr);
    QCOMPARE(thumbnail->image.size(), QSize(32, 24));
    QCOMPARE(thumbnail->cover, (VfsPath{archive.path.host, QStringLiteral("001.webp")}));
    QVERIFY(!thumbnail->error);
}

void TestThumbnailService::request_archiveThatCannotBeOpened_failsWithTheReason()
{
    // A folder that cannot be listed has no cover; an archive that cannot be
    // opened is an error of its own (docs/milestones/M9-zip-cbz.md, 封面).
    ThumbnailService service(*vfs_, *loader_, *scheduler_);
    const VfsNode archive = Node(QStringLiteral("Broken.zip"), NodeKind::Archive);
    service.Request({archive}, kBox);
    QVERIFY(WaitForJobs(service));
    const Thumbnail* thumbnail = service.Find(archive, kBox);
    QVERIFY(thumbnail != nullptr);
    QVERIFY(thumbnail->image.isNull());
    QVERIFY(thumbnail->error);
    QCOMPARE(thumbnail->error->path, archive.path);
    QCOMPARE(thumbnail->error->stage, LoadError::Stage::Read);
    QVERIFY(thumbnail->error->read_error);
    QCOMPARE(thumbnail->error->read_error->kind, VfsError::Kind::Corrupt);
}

void TestThumbnailService::request_folderThatCannotBeListed_failsWithTheReason()
{
    // As an archive that cannot be opened: why, for the tooltip and the
    // error list (docs/milestones/M10-progress-diagnostics.md, 錯誤清單).
    backend_->AddFolder(JoinPath(kFolder, QStringLiteral("私人")), {});
    backend_->SetError(JoinPath(kFolder, QStringLiteral("私人")), VfsError::Kind::AccessDenied);
    ThumbnailService service(*vfs_, *loader_, *scheduler_);
    const VfsNode folder = Node(QStringLiteral("私人"), NodeKind::Folder);

    service.Request({folder}, kBox);
    QVERIFY(WaitForJobs(service));

    const Thumbnail* thumbnail = service.Find(folder, kBox);
    QVERIFY(thumbnail != nullptr);
    QVERIFY(thumbnail->image.isNull());
    QVERIFY(thumbnail->error);
    QCOMPARE(thumbnail->error->path, folder.path);
    QCOMPARE(thumbnail->error->stage, LoadError::Stage::Read);
    QVERIFY(thumbnail->error->read_error);
    QCOMPARE(thumbnail->error->read_error->kind, VfsError::Kind::AccessDenied);
}

void TestThumbnailService::request_unexpectedException_failsInsteadOfStayingUnfinished()
{
    // An exception that is not a std::exception ends the job as a failure:
    // the cell does not show "loading" until the program ends.
    ThumbnailService service(*vfs_, *loader_, *scheduler_);
    backend_->ThrowOnRead(JoinPath(kFolder, QStringLiteral("001.jpg")));
    const VfsNode node = Node(QStringLiteral("001.jpg"), NodeKind::Image);
    QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral("unknown exception")));
    service.Request({node}, kBox);
    QVERIFY(WaitForJobs(service));
    const Thumbnail* thumbnail = service.Find(node, kBox);
    QVERIFY(thumbnail != nullptr && thumbnail->error.has_value());
    QCOMPARE(thumbnail->error->stage, LoadError::Stage::Read);
    QCOMPARE(thumbnail->error->reason, LoadError::Reason::Other);
    QCOMPARE(thumbnail->error->path, node.path);
}

void TestThumbnailService::request_done_isNotLoadedAgain()
{
    ThumbnailService service(*vfs_, *loader_, *scheduler_);
    const VfsNode node = Node(QStringLiteral("001.jpg"), NodeKind::Image);
    service.Request({node}, kBox);
    QVERIFY(WaitForJobs(service));
    service.Request({node}, kBox);
    QCOMPARE(service.GetJobCount(), 0);
}

void TestThumbnailService::request_signal_arrivesOnTheMainThread()
{
    ThumbnailService service(*vfs_, *loader_, *scheduler_);
    QThread* thread = nullptr;
    connect(&service, &ThumbnailService::ThumbnailChanged, this,
            [&thread] { thread = QThread::currentThread(); });
    service.Request({Node(QStringLiteral("001.jpg"), NodeKind::Image)}, kBox);
    QTRY_VERIFY_WITH_TIMEOUT(thread != nullptr, kTimeoutMs);
    QCOMPARE(thread, QThread::currentThread());
}

void TestThumbnailService::request_newRequest_dropsTheJobsNoLongerWanted()
{
    // Scrolling on: the jobs of the items scrolled away are dropped, those
    // still reading too. Both reading threads wait reading the folders'
    // covers, which then fail: what the dropped jobs hand over is not taken.
    // (Not in a listing: once dropped, it stops at once, M21.)
    ThumbnailService service(*vfs_, *loader_, *scheduler_);
    const VfsNode slow_1 = Node(QStringLiteral("Slow 1"), NodeKind::Folder);
    const VfsNode slow_2 = Node(QStringLiteral("Slow 2"), NodeKind::Folder);
    QList<VfsPath> covers;
    for (const VfsNode& folder : {slow_1, slow_2}) {
        backend_->AddFolder(folder.path.host, {{QStringLiteral("001.jpg"), NodeKind::Image}});
        covers << VfsPath{JoinPath(folder.path.host, QStringLiteral("001.jpg")), QString()};
        backend_->BlockRead(covers.last());  // and not there: reading it fails
    }
    // Whatever happens: a read still blocked would keep the scheduler from
    // finishing.
    const auto unblock = qScopeGuard([this, &covers] {
        for (const VfsPath& cover : std::as_const(covers)) {
            backend_->UnblockRead(cover);
        }
    });
    const VfsNode scrolled_away = Node(QStringLiteral("001.jpg"), NodeKind::Image);
    const VfsNode visible = Node(QStringLiteral("002.png"), NodeKind::Image);
    service.Request({slow_1, slow_2, scrolled_away}, kBox);
    // Both reading the covers, past the listings: a job dropped while still
    // listing would stop there, before reading.
    QTRY_VERIFY_WITH_TIMEOUT(
        backend_->GetReadCount(covers[0]) == 1 && backend_->GetReadCount(covers[1]) == 1,
        kTimeoutMs);
    QCOMPARE(service.GetJobStage(slow_1, kBox), Stage::Reading);
    QCOMPARE(service.GetJobStage(slow_2, kBox), Stage::Reading);
    QCOMPARE(service.GetJobStage(scrolled_away, kBox), Stage::Queued);
    QCOMPARE(service.GetJobCount(), 3);

    service.Request({visible}, kBox);
    QCOMPARE(service.GetJobCount(), 1);
    QCOMPARE(service.GetJobStage(slow_1, kBox), Stage::None);
    for (const VfsPath& cover : covers) {
        backend_->UnblockRead(cover);
    }
    QVERIFY(WaitForJobs(service));
    QVERIFY(scheduler_->WaitForIdle(kTimeoutMs));
    QCOMPARE(backend_->GetReadCount(covers[0]), 1);  // they ran on, and handed over
    QCoreApplication::processEvents();               // what a dropped job hands over is not taken
    QVERIFY(service.Find(visible, kBox) != nullptr);
    QVERIFY(service.Find(scrolled_away, kBox) == nullptr);
    QVERIFY(service.Find(slow_1, kBox) == nullptr);
    QVERIFY(service.Find(slow_2, kBox) == nullptr);
}

void TestThumbnailService::request_eachForItsOwnBox_makesEachForItsBox()
{
    // The double page's slider thumbnails (M13): a wide page alone larger
    // than the pages side by side; the same item for two boxes is two jobs.
    ThumbnailService service(*vfs_, *loader_, *scheduler_);
    const VfsNode first = Node(QStringLiteral("001.jpg"), NodeKind::Image);  // 64 x 48
    const VfsNode second = Node(QStringLiteral("002.png"), NodeKind::Image);
    const QSize wide_box(48, 16);
    service.Request(QList<ThumbnailRequest>{{first, kBox}, {first, wide_box}, {second, wide_box}});
    QCOMPARE(service.GetJobCount(), 3);
    QVERIFY(WaitForJobs(service));
    QCOMPARE(service.Find(first, kBox)->image.size(), QSize(32, 24));
    QCOMPARE(service.Find(first, wide_box)->image.size(), QSize(21, 16));
    QVERIFY(service.Find(second, wide_box) != nullptr);
    QVERIFY(service.Find(second, kBox) == nullptr);

    // Another request replaces it, whatever the boxes: the jobs no longer
    // asked for are dropped.
    const VfsNode slow = Node(QStringLiteral("Slow"), NodeKind::Folder);
    backend_->AddFolder(slow.path.host, {});
    backend_->Block(slow.path.host);
    const VfsNode broken = Node(QStringLiteral("003.jpg"), NodeKind::Image);
    service.Request(QList<ThumbnailRequest>{{slow, kBox}, {slow, wide_box}, {broken, kBox}});
    QCOMPARE(service.GetJobCount(), 3);
    service.Request(QList<ThumbnailRequest>{{slow, wide_box}});
    QCOMPARE(service.GetJobStage(broken, kBox), Stage::None);
    QVERIFY(service.GetJobStage(slow, wide_box) != Stage::None);
    backend_->Unblock(slow.path.host);
    QVERIFY(WaitForJobs(service));
    QVERIFY(service.Find(slow, wide_box) != nullptr);
}

void TestThumbnailService::request_newRequest_keepsReadJobsStillWanted()
{
    // A job whose file was read waits for a decoding thread: still asked
    // for, it keeps its place and the file it read.
    ThumbnailService service(*vfs_, *loader_, *scheduler_);
    DecodeGate gate(*scheduler_);
    const VfsNode first = Node(QStringLiteral("001.jpg"), NodeKind::Image);
    const VfsNode second = Node(QStringLiteral("002.png"), NodeKind::Image);
    service.Request({first}, kBox);
    QTRY_COMPARE_WITH_TIMEOUT(service.GetJobStage(first, kBox), Stage::Read, kTimeoutMs);
    service.Request({second, first}, kBox);
    QCOMPARE(service.GetJobStage(first, kBox), Stage::Read);
    QCOMPARE(service.GetJobCount(), 2);
    gate.Release();
    QVERIFY(WaitForJobs(service));
    QVERIFY(service.Find(first, kBox) != nullptr);
    QVERIFY(service.Find(second, kBox) != nullptr);
}

void TestThumbnailService::request_newRequest_dropsReadJobsNoLongerWanted()
{
    // Reading is faster than decoding on an SSD: without this, the files of
    // the items scrolled away would pile up in memory waiting to be decoded,
    // ahead of the items in view.
    ThumbnailService service(*vfs_, *loader_, *scheduler_);
    DecodeGate gate(*scheduler_);
    const VfsNode scrolled_away = Node(QStringLiteral("001.jpg"), NodeKind::Image);
    const VfsNode visible = Node(QStringLiteral("002.png"), NodeKind::Image);
    service.Request({scrolled_away}, kBox);
    QTRY_COMPARE_WITH_TIMEOUT(service.GetJobStage(scrolled_away, kBox), Stage::Read, kTimeoutMs);
    service.Request({visible}, kBox);
    QCOMPARE(service.GetJobStage(scrolled_away, kBox), Stage::None);
    QCOMPARE(service.GetJobCount(), 1);
    gate.Release();
    QVERIFY(WaitForJobs(service));
    QVERIFY(scheduler_->WaitForIdle(kTimeoutMs));
    QCoreApplication::processEvents();
    QVERIFY(service.Find(scrolled_away, kBox) == nullptr);
    QVERIFY(service.Find(visible, kBox) != nullptr);
}

void TestThumbnailService::forget_jobInProgress_isDroppedAndMadeAgain()
{
    // Refreshing while a thumbnail is being made: what it makes from the file
    // as it was is not kept, and it is made again.
    ThumbnailService service(*vfs_, *loader_, *scheduler_);
    DecodeGate gate(*scheduler_);
    const VfsNode node = Node(QStringLiteral("001.jpg"), NodeKind::Image);
    service.Request({node}, kBox);
    QTRY_COMPARE_WITH_TIMEOUT(service.GetJobStage(node, kBox), Stage::Read, kTimeoutMs);
    service.Forget({node});
    QCOMPARE(service.GetJobCount(), 0);
    gate.Release();
    QVERIFY(scheduler_->WaitForIdle(kTimeoutMs));
    QCoreApplication::processEvents();
    QVERIFY(service.Find(node, kBox) == nullptr);
    service.Request({node}, kBox);
    QVERIFY(WaitForJobs(service));
    QVERIFY(service.Find(node, kBox) != nullptr);
}

void TestThumbnailService::find_changedFile_isNotTheOldThumbnail()
{
    ThumbnailService service(*vfs_, *loader_, *scheduler_);
    const VfsNode node = Node(QStringLiteral("001.jpg"), NodeKind::Image, 1);
    service.Request({node}, kBox);
    QVERIFY(WaitForJobs(service));
    QVERIFY(service.Find(node, kBox) != nullptr);
    VfsNode changed = Node(QStringLiteral("001.jpg"), NodeKind::Image, 2);
    QVERIFY(service.Find(changed, kBox) == nullptr);
    changed = node;
    changed.size = node.size + 1;
    QVERIFY(service.Find(changed, kBox) == nullptr);
}

void TestThumbnailService::find_otherBox_isNotTheSameThumbnail()
{
    // Another thumbnail size or screen scale needs its own thumbnail.
    ThumbnailService service(*vfs_, *loader_, *scheduler_);
    const VfsNode node = Node(QStringLiteral("001.jpg"), NodeKind::Image);
    service.Request({node}, kBox);
    QVERIFY(WaitForJobs(service));
    QVERIFY(service.Find(node, QSize(48, 48)) == nullptr);
    service.Request({node}, QSize(16, 16));
    QVERIFY(WaitForJobs(service));
    const Thumbnail* small = service.Find(node, QSize(16, 16));
    const Thumbnail* large = service.Find(node, kBox);
    QVERIFY(small != nullptr && large != nullptr);
    QCOMPARE(small->image.size(), QSize(16, 12));
    QCOMPARE(large->image.size(), QSize(32, 24));
}

void TestThumbnailService::cache_overTheLimit_dropsTheLeastRecentlyUsed()
{
    // Room for two 32 x 24 thumbnails (3 KB each).
    ThumbnailService service(*vfs_, *loader_, *scheduler_, 7 * 1024);
    const VfsNode first = Node(QStringLiteral("001.jpg"), NodeKind::Image);
    const VfsNode second = Node(QStringLiteral("002.png"), NodeKind::Image);
    const VfsNode third = Node(QStringLiteral("Vol 1"), NodeKind::Folder);
    service.Request({first}, kBox);
    QVERIFY(WaitForJobs(service));
    service.Request({second}, kBox);
    QVERIFY(WaitForJobs(service));
    QVERIFY(service.Find(first, kBox) != nullptr);  // used: the second is now the oldest
    service.Request({third}, kBox);
    QVERIFY(WaitForJobs(service));
    QVERIFY(service.Find(first, kBox) != nullptr);
    QVERIFY(service.Find(second, kBox) == nullptr);
    QVERIFY(service.Find(third, kBox) != nullptr);
}

void TestThumbnailService::setMaxCacheBytes_smaller_dropsTheLeastRecentlyUsed()
{
    // The settings changed while running (cache.thumbnail_memory_limit_mb).
    ThumbnailService service(*vfs_, *loader_, *scheduler_);
    const VfsNode first = Node(QStringLiteral("001.jpg"), NodeKind::Image);
    const VfsNode second = Node(QStringLiteral("002.png"), NodeKind::Image);
    const VfsNode third = Node(QStringLiteral("Vol 1"), NodeKind::Folder);
    for (const VfsNode& node : {first, second, third}) {
        service.Request({node}, kBox);
        QVERIFY(WaitForJobs(service));
    }
    QCOMPARE(service.GetMaxCacheBytes(), ThumbnailService::kDefaultCacheBytes);
    service.SetMaxCacheBytes(4 * 1024);  // room for one 32 x 24 thumbnail (3 KB)
    QCOMPARE(service.GetMaxCacheBytes(), qint64(4 * 1024));
    QVERIFY(service.Find(first, kBox) == nullptr);
    QVERIFY(service.Find(second, kBox) == nullptr);
    QVERIFY(service.Find(third, kBox) != nullptr);
}

void TestThumbnailService::request_cacheFull_keepsTheThumbnailsInView()
{
    // The cache smaller than three screens (docs/milestones/M32-performance-
    // settings.md, IMP 的觀察 1): the thumbnail in view, made first and so
    // the least recently used, stays; room for two 32 x 24 thumbnails (3 KB
    // each).
    ThumbnailService service(*vfs_, *loader_, *scheduler_, 7 * 1024);
    const VfsNode in_view = Node(QStringLiteral("001.jpg"), NodeKind::Image);
    const VfsNode next = Node(QStringLiteral("002.png"), NodeKind::Image);
    const VfsNode after = Node(QStringLiteral("Vol 1"), NodeKind::Folder);
    service.Request({in_view}, kBox, 1);
    QVERIFY(WaitForJobs(service));
    service.Request({in_view, next, after}, kBox, 1);
    QVERIFY(WaitForJobs(service));
    QVERIFY(service.Find(in_view, kBox) != nullptr);
}

void TestThumbnailService::request_aheadThatWouldNotFit_isNotMade()
{
    // Made, it would only push out what is nearer: not made, so that
    // scrolling does not make and drop the same thumbnails again and again.
    // Room for two 32 x 24 thumbnails: the one in view and the next.
    ThumbnailService service(*vfs_, *loader_, *scheduler_, 7 * 1024);
    const VfsNode in_view = Node(QStringLiteral("001.jpg"), NodeKind::Image);
    const VfsNode next = Node(QStringLiteral("002.png"), NodeKind::Image);
    const VfsNode after = Node(QStringLiteral("Vol 1"), NodeKind::Folder);
    service.Request({in_view}, kBox, 1);
    QVERIFY(WaitForJobs(service));
    service.Request({in_view, next, after}, kBox, 1);
    QCOMPARE(service.GetJobStage(after, kBox), Stage::None);
    QVERIFY(WaitForJobs(service));
    QVERIFY(service.Find(next, kBox) != nullptr);
    QVERIFY(service.Find(after, kBox) == nullptr);
    QVERIFY(service.GetCacheBytes() <= service.GetMaxCacheBytes());
}

void TestThumbnailService::request_cacheFull_dropsThoseNotAskedForBeforeThoseAhead()
{
    // Room for three 32 x 24 thumbnails: the one no longer asked for goes.
    ThumbnailService service(*vfs_, *loader_, *scheduler_, 10 * 1024);
    const VfsNode earlier = Node(QStringLiteral("Vol 2.zip"), NodeKind::Archive);
    const VfsNode in_view = Node(QStringLiteral("001.jpg"), NodeKind::Image);
    const VfsNode next = Node(QStringLiteral("002.png"), NodeKind::Image);
    const VfsNode after = Node(QStringLiteral("Vol 1"), NodeKind::Folder);
    service.Request({earlier}, kBox, 1);
    QVERIFY(WaitForJobs(service));
    service.Request({in_view, next, after}, kBox, 1);
    QVERIFY(WaitForJobs(service));
    QVERIFY(service.Find(earlier, kBox) == nullptr);
    for (const VfsNode& node : {in_view, next, after}) {
        QVERIFY2(service.Find(node, kBox) != nullptr, qPrintable(node.name));
    }
}

void TestThumbnailService::request_cacheFull_dropsTheFarthestAheadFirst()
{
    // Room for three 32 x 24 thumbnails, those ahead made earlier and the
    // first in view the least recently used: the one farthest ahead goes.
    ThumbnailService service(*vfs_, *loader_, *scheduler_, 10 * 1024);
    const VfsNode first = Node(QStringLiteral("001.jpg"), NodeKind::Image);
    const VfsNode next = Node(QStringLiteral("002.png"), NodeKind::Image);
    const VfsNode after = Node(QStringLiteral("Vol 1"), NodeKind::Folder);
    const VfsNode added = Node(QStringLiteral("Vol 2.zip"), NodeKind::Archive);
    for (const VfsNode& node : {first, next, after}) {
        service.Request({node}, kBox, 1);
        QVERIFY(WaitForJobs(service));
    }
    service.Request({added, first, next, after}, kBox, 2);
    QVERIFY(WaitForJobs(service));
    for (const VfsNode& node : {added, first, next}) {
        QVERIFY2(service.Find(node, kBox) != nullptr, qPrintable(node.name));
    }
    QVERIFY(service.Find(after, kBox) == nullptr);
}

void TestThumbnailService::setMaxCacheBytes_belowWhatIsInView_keepsItPastTheLimit()
{
    // What is in view stays, past the limit (as the page shown, past the
    // page cache's): room for one 32 x 24 thumbnail, two in view.
    ThumbnailService service(*vfs_, *loader_, *scheduler_);
    const VfsNode first = Node(QStringLiteral("001.jpg"), NodeKind::Image);
    const VfsNode second = Node(QStringLiteral("002.png"), NodeKind::Image);
    service.Request({first, second}, kBox, 2);
    QVERIFY(WaitForJobs(service));
    service.SetMaxCacheBytes(4 * 1024);
    QVERIFY(service.Find(first, kBox) != nullptr);
    QVERIFY(service.Find(second, kBox) != nullptr);
    QVERIFY(service.GetCacheBytes() > service.GetMaxCacheBytes());
}

void TestThumbnailService::getCacheBytes_thumbnailsKept_countsWhatTheyTake()
{
    // For the debug overlay (docs/milestones/M8-cache-and-timing.md, 圖 1).
    ThumbnailService service(*vfs_, *loader_, *scheduler_);
    QCOMPARE(service.GetCacheBytes(), qint64(0));
    const VfsNode image = Node(QStringLiteral("001.jpg"), NodeKind::Image);
    service.Request({image}, kBox);
    QVERIFY(WaitForJobs(service));
    const Thumbnail* thumbnail = service.Find(image, kBox);
    QVERIFY(thumbnail != nullptr);
    QVERIFY(service.GetCacheBytes() >= thumbnail->image.sizeInBytes());
    service.Forget({image});
    QCOMPARE(service.GetCacheBytes(), qint64(0));
}

void TestThumbnailService::forget_nodes_dropsTheirThumbnails()
{
    // Refreshing makes them again, whatever their sizes and dates.
    ThumbnailService service(*vfs_, *loader_, *scheduler_);
    const VfsNode image = Node(QStringLiteral("001.jpg"), NodeKind::Image);
    const VfsNode folder = Node(QStringLiteral("Vol 1"), NodeKind::Folder);
    const VfsNode other = Node(QStringLiteral("002.png"), NodeKind::Image);
    service.Request({image, folder, other}, kBox);
    QVERIFY(WaitForJobs(service));
    service.Request({image}, QSize(16, 16));
    QVERIFY(WaitForJobs(service));
    service.Forget({image, folder});
    QVERIFY(service.Find(image, kBox) == nullptr);
    QVERIFY(service.Find(image, QSize(16, 16)) == nullptr);
    QVERIFY(service.Find(folder, kBox) == nullptr);
    QVERIFY(service.Find(other, kBox) != nullptr);
}

void TestThumbnailService::destructor_jobsRunning_dropsTheirResults()
{
    auto service = std::make_unique<ThumbnailService>(*vfs_, *loader_, *scheduler_);
    const VfsNode slow = Node(QStringLiteral("Slow"), NodeKind::Folder);
    // The job waits reading the folder's cover, which then fails, and hands
    // that over (not in a listing: once dropped, it stops at once, M21).
    const VfsPath cover{JoinPath(slow.path.host, QStringLiteral("001.jpg")), QString()};
    backend_->AddFolder(slow.path.host, {{QStringLiteral("001.jpg"), NodeKind::Image}});
    backend_->BlockRead(cover);
    // Whatever happens: a read still blocked would keep the scheduler from
    // finishing.
    const auto unblock = qScopeGuard([this, &cover] { backend_->UnblockRead(cover); });
    service->Request({slow, Node(QStringLiteral("001.jpg"), NodeKind::Image)}, kBox);
    // Reading the cover, past the listing: one still listing would stop there.
    QTRY_COMPARE_WITH_TIMEOUT(backend_->GetReadCount(cover), 1, kTimeoutMs);
    QCOMPARE(service->GetJobStage(slow, kBox), Stage::Reading);
    service.reset();  // the view closes while a job runs
    backend_->UnblockRead(cover);
    QVERIFY(scheduler_->WaitForIdle(kTimeoutMs));
    QCOMPARE(backend_->GetReadCount(cover), 1);  // it ran on, and handed over
    QCoreApplication::processEvents();           // nothing is delivered to the deleted service
}

void TestThumbnailService::request_imageOnlyInTheCloud_isNotRead()
{
    // Reading it would download it: no thumbnail, no error, nothing read.
    const VfsNode node = Node(QStringLiteral("001.jpg"), NodeKind::Image);
    backend_->SetOnlyInTheCloud(node.path.host);
    ThumbnailService service(*vfs_, *loader_, *scheduler_);
    service.Request({node}, kBox);
    QVERIFY(WaitForJobs(service));
    const Thumbnail* thumbnail = service.Find(node, kBox);
    QVERIFY(thumbnail != nullptr);
    QVERIFY(thumbnail->only_in_the_cloud);
    QVERIFY(thumbnail->image.isNull());
    QVERIFY(!thumbnail->error);
    QCOMPARE(backend_->GetReadCount(node.path), 0);
}

void TestThumbnailService::request_archiveOnlyInTheCloud_isNotOpened()
{
    const VfsNode archive = Node(QStringLiteral("Vol 2.zip"), NodeKind::Archive);
    backend_->SetOnlyInTheCloud(archive.path.host);
    ThumbnailService service(*vfs_, *loader_, *scheduler_);
    service.Request({archive}, kBox);
    QVERIFY(WaitForJobs(service));
    const Thumbnail* thumbnail = service.Find(archive, kBox);
    QVERIFY(thumbnail != nullptr);
    QVERIFY(thumbnail->only_in_the_cloud);
    QVERIFY(thumbnail->image.isNull());
    QVERIFY(!thumbnail->error);
    QCOMPARE(archives_->GetListCount(), 0);
    QCOMPARE(archives_->GetReadCount(VfsPath{archive.path.host, QStringLiteral("001.webp")}), 0);
}

void TestThumbnailService::request_folderWhoseCoverIsOnlyInTheCloud_doesNotReadIt()
{
    // Listing the folder downloads nothing; its first image would be.
    const VfsNode folder = Node(QStringLiteral("Vol 1"), NodeKind::Folder);
    const QString cover = JoinPath(kFolder, QStringLiteral("Vol 1/001.webp"));
    backend_->SetOnlyInTheCloud(cover);
    ThumbnailService service(*vfs_, *loader_, *scheduler_);
    service.Request({folder}, kBox);
    QVERIFY(WaitForJobs(service));
    const Thumbnail* thumbnail = service.Find(folder, kBox);
    QVERIFY(thumbnail != nullptr);
    QVERIFY(thumbnail->only_in_the_cloud);
    QVERIFY(thumbnail->image.isNull());
    QVERIFY(!thumbnail->error);
    QCOMPARE(backend_->GetReadCount(cover), 0);
}

void TestThumbnailService::forgetOnlyInTheCloud_downloadedMeanwhile_madeWhenAskedAgain()
{
    // Opened in the viewer, it was downloaded: once forgotten (back in the
    // thumbnail mode), the view is told and the thumbnail made; the others
    // stay.
    const VfsNode node = Node(QStringLiteral("001.jpg"), NodeKind::Image);
    const VfsNode other = Node(QStringLiteral("002.png"), NodeKind::Image);
    backend_->SetOnlyInTheCloud(node.path.host);
    ThumbnailService service(*vfs_, *loader_, *scheduler_);
    service.Request({node, other}, kBox);
    QVERIFY(WaitForJobs(service));
    QVERIFY(service.Find(node, kBox) != nullptr && service.Find(node, kBox)->only_in_the_cloud);
    backend_->SetLocal(node.path.host);
    QSignalSpy changed(&service, &ThumbnailService::ThumbnailChanged);
    service.ForgetOnlyInTheCloud();
    QCOMPARE(changed.count(), 1);
    QCOMPARE(changed.at(0).at(0).value<VfsPath>(), node.path);
    QVERIFY(service.Find(node, kBox) == nullptr);
    QVERIFY(service.Find(other, kBox) != nullptr);
    service.Request({node}, kBox);
    QVERIFY(WaitForJobs(service));
    const Thumbnail* made = service.Find(node, kBox);
    QVERIFY(made != nullptr && !made->image.isNull() && !made->only_in_the_cloud);
    QCOMPARE(backend_->GetReadCount(node.path), 1);
    changed.clear();
    service.ForgetOnlyInTheCloud();  // none left
    QCOMPARE(changed.count(), 0);
}

void TestThumbnailService::request_archiveHeldOff_keepsNothingAndIsMadeWhenAskedAgain()
{
    // Not an error, nor kept: asked for again once the operation is done.
    const VfsNode archive = Node(QStringLiteral("Vol 2.zip"), NodeKind::Archive);
    archives_->SetError(VfsPath{archive.path.host, QString()}, VfsError::Kind::Busy);
    ThumbnailService service(*vfs_, *loader_, *scheduler_);
    QSignalSpy changed(&service, &ThumbnailService::ThumbnailChanged);
    QSignalSpy held(&service, &ThumbnailService::ThumbnailHeldOff);
    service.Request({archive}, kBox);
    QVERIFY(WaitForJobs(service));
    QVERIFY(service.Find(archive, kBox) == nullptr);
    QCOMPARE(changed.count(), 0);
    QCOMPARE(held.count(), 1);  // to be asked for again (code review)
    QCOMPARE(held.at(0).at(0).value<VfsPath>(), archive.path);
    archives_->ClearError(archive.path.host);
    service.Request({archive}, kBox);
    QVERIFY(WaitForJobs(service));
    const Thumbnail* made = service.Find(archive, kBox);
    QVERIFY(made != nullptr && !made->image.isNull());
}

void TestThumbnailService::request_coverReadHeldOff_keepsNothing()
{
    // Listed before the hold, read after it began.
    const VfsNode archive = Node(QStringLiteral("Vol 2.zip"), NodeKind::Archive);
    archives_->SetReadError(VfsPath{archive.path.host, QStringLiteral("001.webp")},
                            VfsError::Kind::Busy);
    ThumbnailService service(*vfs_, *loader_, *scheduler_);
    service.Request({archive}, kBox);
    QVERIFY(WaitForJobs(service));
    QVERIFY(service.Find(archive, kBox) == nullptr);
}

}  // namespace tsuzuku

QTEST_MAIN(tsuzuku::TestThumbnailService)
#include "test_ThumbnailService.moc"
