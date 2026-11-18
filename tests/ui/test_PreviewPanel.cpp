#include <QCoreApplication>
#include <QImage>
#include <QRegularExpression>
#include <QSemaphore>
#include <QSignalSpy>
#include <QTest>

#include <memory>

#include "../image/TestImages.h"
#include "../vfs/FakeBackend.h"
#include "image/ImageLoader.h"
#include "ui/PreviewPanel.h"
#include "utils/TaskScheduler.h"
#include "vfs/ContentNavigator.h"
#include "vfs/Vfs.h"

namespace tsuzuku {

namespace {

constexpr int kTimeoutMs = 10000;
const QString kFolder = QStringLiteral("D:/manga/Vol 1");

VfsPath PathOf(const QString& name)
{
    return VfsPath{JoinPath(kFolder, name), QString()};
}

// Holds every decoding thread of a scheduler until released: the pages wait
// to be decoded.
class DecodeGate {
public:
    explicit DecodeGate(TaskScheduler& scheduler)
        : count_(scheduler.GetThreadCount(TaskScheduler::Lane::Decode))
    {
        for (int i = 0; i < count_; ++i) {
            scheduler.Submit(TaskScheduler::Lane::Decode, TaskScheduler::Priority::Current,
                             [this](const TaskToken&) {
                                 started_.release();
                                 gate_.tryAcquire(1, kTimeoutMs);
                             });
        }
        started_.tryAcquire(count_, kTimeoutMs);
    }

    ~DecodeGate() { gate_.release(count_); }

private:
    const int count_;
    QSemaphore started_;
    QSemaphore gate_;
};

// The pixels a widget shows, to compare with an image.
QImage Pixels(QWidget& widget)
{
    return widget.grab().toImage().convertToFormat(QImage::Format_RGB32);
}

// How actual differs from expected (in RGB): its size, or its first pixel
// that is not the same. Empty when they are the same.
QString PixelDifference(const QImage& actual, const QImage& expected)
{
    if (actual.size() != expected.size()) {
        return QStringLiteral("%1x%2 instead of %3x%4")
            .arg(actual.width())
            .arg(actual.height())
            .arg(expected.width())
            .arg(expected.height());
    }
    const QImage a = actual.convertToFormat(QImage::Format_RGB32);
    const QImage b = expected.convertToFormat(QImage::Format_RGB32);
    for (int y = 0; y < a.height(); ++y) {
        for (int x = 0; x < a.width(); ++x) {
            if (a.pixel(x, y) != b.pixel(x, y)) {
                return QStringLiteral("pixel %1,%2 is %3 instead of %4")
                    .arg(x)
                    .arg(y)
                    .arg(a.pixel(x, y), 8, 16, QLatin1Char('0'))
                    .arg(b.pixel(x, y), 8, 16, QLatin1Char('0'));
            }
        }
    }
    return {};
}

}  // namespace

class TestPreviewPanel : public QObject {
    Q_OBJECT

private slots:
    void init();
    void cleanup();
    void showPage_listedImage_isShownWithItsPageNumber();
    void showPage_beforeTheLocationIsListed_findsItsPageOnceListed();
    void showPage_slowPage_saysLoadingAfterAMoment();
    void showPage_anotherPage_keepsThePageBeforeUntilReady();
    void showPage_brokenImage_isShownAsFailed();
    void paint_pageAt100Percent_drawsItsPixels();
    void paint_pageScaledDown_drawsTheScaledImage1To1();
    void resize_smaller_scalesThePageAgain();
    void refresh_imageGone_showsThePageInItsPlace();
    void refresh_noImagesLeft_saysSo();
    void escape_asksToLeave();
    void clear_pageLoading_nothingIsShown();

private:
    // Lists kFolder and waits until it is.
    bool NavigateAndWait();
    // A panel with a viewport of size, shown.
    std::unique_ptr<PreviewPanel> MakePanel(QSize size);
    // Shows the page of name in panel and waits until it is shown.
    static bool ShowAndWait(PreviewPanel& panel, const QString& name);

    std::unique_ptr<FakeBackend> backend_;
    std::unique_ptr<Vfs> vfs_;
    std::unique_ptr<ContentNavigator> navigator_;
    std::unique_ptr<ImageLoader> loader_;
    std::unique_ptr<TaskScheduler> scheduler_;
};

void TestPreviewPanel::init()
{
    backend_ = std::make_unique<FakeBackend>();
    backend_->AddFolder(kFolder, {{QStringLiteral("001.jpg")},
                                  {QStringLiteral("002.png")},
                                  {QStringLiteral("003.png")},
                                  {QStringLiteral("004.jpg")}});
    const auto add = [this](const QString& name, const QString& test_image) {
        backend_->AddFile(JoinPath(kFolder, name), ReadTestImage(test_image));
    };
    add(QStringLiteral("001.jpg"), QStringLiteral("jpeg/baseline.jpg"));  // all 64×48
    add(QStringLiteral("002.png"), QStringLiteral("png/rgb.png"));
    add(QStringLiteral("003.png"), QStringLiteral("png/rgba.png"));
    add(QStringLiteral("004.jpg"), QStringLiteral("broken/jpeg-corrupt.jpg"));
    vfs_ = std::make_unique<Vfs>(*backend_);
    navigator_ = std::make_unique<ContentNavigator>(*vfs_);
    loader_ = std::make_unique<ImageLoader>(*vfs_);
    scheduler_ = std::make_unique<TaskScheduler>(2);
}

void TestPreviewPanel::cleanup()
{
    // The tasks use the loader and the file system: they finish first.
    scheduler_.reset();
    loader_.reset();
    navigator_.reset();
    vfs_.reset();
    backend_.reset();
}

bool TestPreviewPanel::NavigateAndWait()
{
    QSignalSpy ready(navigator_.get(), &ContentNavigator::ItemsReady);
    navigator_->Navigate(VfsPath{kFolder, QString()});
    return ready.wait(kTimeoutMs);
}

std::unique_ptr<PreviewPanel> TestPreviewPanel::MakePanel(QSize size)
{
    auto panel = std::make_unique<PreviewPanel>(*navigator_, *loader_, *scheduler_);
    panel->resize(size);
    panel->show();
    if (!QTest::qWaitForWindowExposed(panel.get())) {
        return nullptr;
    }
    return panel;
}

bool TestPreviewPanel::ShowAndWait(PreviewPanel& panel, const QString& name)
{
    QSignalSpy shown(&panel, &PreviewPanel::PageShown);
    panel.ShowPage(PathOf(name));
    return shown.wait(kTimeoutMs);
}

void TestPreviewPanel::showPage_listedImage_isShownWithItsPageNumber()
{
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(320, 240));
    QVERIFY(panel);
    QSignalSpy changed(panel.get(), &PreviewPanel::PageChanged);
    QVERIFY(ShowAndWait(*panel, QStringLiteral("002.png")));
    QCOMPARE(panel->GetPageCount(), 4);
    QCOMPARE(panel->GetPageIndex(), 1);
    QCOMPARE(panel->GetPagePath(), PathOf(QStringLiteral("002.png")));
    QVERIFY(changed.count() >= 1);
    QVERIFY(!panel->IsLoading());
    QVERIFY(panel->GetNotice().isEmpty());
    QCOMPARE(panel->GetPage().path, PathOf(QStringLiteral("002.png")));
    QVERIFY(panel->GetPage().image.has_value());
    QCOMPARE(panel->GetGeometry().GetImageSize(), QSize(64, 48));
}

void TestPreviewPanel::showPage_beforeTheLocationIsListed_findsItsPageOnceListed()
{
    // An image opened from the command line is shown while its folder is
    // listed.
    const auto panel = MakePanel(QSize(320, 240));
    QVERIFY(panel);
    QSignalSpy ready(navigator_.get(), &ContentNavigator::ItemsReady);
    navigator_->Navigate(VfsPath{kFolder, QString()});
    panel->ShowPage(PathOf(QStringLiteral("003.png")));
    QCOMPARE(panel->GetPageIndex(), -1);
    QVERIFY(ready.wait(kTimeoutMs));
    QCOMPARE(panel->GetPageIndex(), 2);
    QCOMPARE(panel->GetPageCount(), 4);
}

void TestPreviewPanel::showPage_slowPage_saysLoadingAfterAMoment()
{
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(320, 240));
    QVERIFY(panel);
    QSignalSpy shown(panel.get(), &PreviewPanel::PageShown);
    {
        const DecodeGate gate(*scheduler_);
        panel->ShowPage(PathOf(QStringLiteral("001.jpg")));
        QVERIFY(panel->IsLoading());
        QVERIFY(panel->GetNotice().isEmpty());
        QTRY_COMPARE_WITH_TIMEOUT(panel->GetNotice(), QStringLiteral("Loading…"), kTimeoutMs);
    }
    QVERIFY(shown.wait(kTimeoutMs));
    QVERIFY(panel->GetNotice().isEmpty());
}

void TestPreviewPanel::showPage_anotherPage_keepsThePageBeforeUntilReady()
{
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(320, 240));
    QVERIFY(panel);
    QVERIFY(ShowAndWait(*panel, QStringLiteral("001.jpg")));
    QSignalSpy shown(panel.get(), &PreviewPanel::PageShown);
    panel->ShowPage(PathOf(QStringLiteral("002.png")));
    QCOMPARE(panel->GetPagePath(), PathOf(QStringLiteral("002.png")));
    QCOMPARE(panel->GetPageIndex(), 1);
    QCOMPARE(panel->GetPage().path, PathOf(QStringLiteral("001.jpg")));  // still shown
    QVERIFY(panel->GetPage().image.has_value());
    QVERIFY(shown.wait(kTimeoutMs));
    QCOMPARE(panel->GetPage().path, PathOf(QStringLiteral("002.png")));
}

void TestPreviewPanel::showPage_brokenImage_isShownAsFailed()
{
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(320, 240));
    QVERIFY(panel);
    QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral("Decode failed")));
    QVERIFY(ShowAndWait(*panel, QStringLiteral("004.jpg")));
    QCOMPARE(panel->GetPageIndex(), 3);
    QVERIFY(!panel->IsLoading());
    QVERIFY(!panel->GetPage().image.has_value());
    QVERIFY(panel->GetPage().error.has_value());
    QVERIFY(!panel->GetGeometry().HasPage());
}

void TestPreviewPanel::paint_pageAt100Percent_drawsItsPixels()
{
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(64, 48));  // the page fits at 100%
    QVERIFY(panel);
    QVERIFY(ShowAndWait(*panel, QStringLiteral("002.png")));
    QCOMPARE(panel->GetGeometry().GetScale(), 1.0);
    QVERIFY(panel->GetScaledImage().isNull());  // drawn from the whole image
    const QString difference =
        PixelDifference(Pixels(*panel->viewport()), panel->GetPage().image->image);
    QVERIFY2(difference.isEmpty(), qPrintable(difference));
}

void TestPreviewPanel::paint_pageScaledDown_drawsTheScaledImage1To1()
{
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(32, 24));  // the page fits at 50%
    QVERIFY(panel);
    QVERIFY(ShowAndWait(*panel, QStringLiteral("002.png")));
    QCOMPARE(panel->GetGeometry().GetScale(), 0.5);
    QCOMPARE(panel->GetScaledImage().size(), QSize(32, 24));
    const QString difference = PixelDifference(Pixels(*panel->viewport()), panel->GetScaledImage());
    QVERIFY2(difference.isEmpty(), qPrintable(difference));
}

void TestPreviewPanel::resize_smaller_scalesThePageAgain()
{
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(64, 48));
    QVERIFY(panel);
    QVERIFY(ShowAndWait(*panel, QStringLiteral("002.png")));
    QVERIFY(panel->GetScaledImage().isNull());
    panel->resize(32, 24);
    QCOMPARE(panel->GetGeometry().GetScale(), 0.5);
    QTRY_COMPARE_WITH_TIMEOUT(panel->GetScaledImage().size(), QSize(32, 24), kTimeoutMs);
}

void TestPreviewPanel::refresh_imageGone_showsThePageInItsPlace()
{
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(320, 240));
    QVERIFY(panel);
    QVERIFY(ShowAndWait(*panel, QStringLiteral("002.png")));
    // Deleted in the file manager: 003.png takes its place.
    backend_->AddFolder(
        kFolder,
        {{QStringLiteral("001.jpg")}, {QStringLiteral("003.png")}, {QStringLiteral("004.jpg")}});
    QSignalSpy shown(panel.get(), &PreviewPanel::PageShown);
    QSignalSpy ready(navigator_.get(), &ContentNavigator::ItemsReady);
    navigator_->Refresh();
    QVERIFY(ready.wait(kTimeoutMs));
    QCOMPARE(panel->GetPagePath(), PathOf(QStringLiteral("003.png")));
    QCOMPARE(panel->GetPageIndex(), 1);
    QVERIFY(shown.wait(kTimeoutMs));
    QCOMPARE(panel->GetPage().path, PathOf(QStringLiteral("003.png")));
}

void TestPreviewPanel::refresh_noImagesLeft_saysSo()
{
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(320, 240));
    QVERIFY(panel);
    QVERIFY(ShowAndWait(*panel, QStringLiteral("001.jpg")));
    backend_->AddFolder(kFolder, {{QStringLiteral("notes.txt"), NodeKind::Other}});
    QSignalSpy no_pages(panel.get(), &PreviewPanel::NoPages);
    QSignalSpy ready(navigator_.get(), &ContentNavigator::ItemsReady);
    navigator_->Refresh();
    QVERIFY(ready.wait(kTimeoutMs));
    QCOMPARE(no_pages.count(), 1);
}

void TestPreviewPanel::escape_asksToLeave()
{
    const auto panel = MakePanel(QSize(320, 240));
    QVERIFY(panel);
    QSignalSpy leave(panel.get(), &PreviewPanel::LeaveRequested);
    QTest::keyClick(panel.get(), Qt::Key_Escape);
    QCOMPARE(leave.count(), 1);
}

void TestPreviewPanel::clear_pageLoading_nothingIsShown()
{
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(320, 240));
    QVERIFY(panel);
    QSignalSpy shown(panel.get(), &PreviewPanel::PageShown);
    panel->ShowPage(PathOf(QStringLiteral("001.jpg")));
    panel->Clear();
    QVERIFY(!panel->IsLoading());
    QVERIFY(panel->GetPagePath().host.isEmpty());
    QCOMPARE(panel->GetPageIndex(), -1);
    QVERIFY(scheduler_->WaitForIdle(kTimeoutMs));
    QCoreApplication::sendPostedEvents();
    QCOMPARE(shown.count(), 0);
    QVERIFY(!panel->GetPage().image.has_value());
}

}  // namespace tsuzuku

QTEST_MAIN(tsuzuku::TestPreviewPanel)
#include "test_PreviewPanel.moc"
