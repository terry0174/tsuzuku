#include <QClipboard>
#include <QCoreApplication>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QHash>
#include <QImageReader>
#include <QLocale>
#include <QMutex>
#include <QPushButton>
#include <QRegularExpression>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QTextDocument>
#include <QTextEdit>
#include <QTextFrame>
#include <QTextTable>
#include <QWaitCondition>

#include <memory>
#include <optional>

#include "../image/TestImages.h"
#include "core/ThemePreference.h"
#include "image/ImageLoader.h"
#include "ui/Appearance.h"
#include "ui/ImageInfoDialog.h"
#include "ui/Theme.h"
#include "utils/TaskScheduler.h"
#include "vfs/FileSystemBackend.h"
#include "vfs/Vfs.h"

namespace tsuzuku {

namespace {

VfsPath TestImageVfsPath(const QString& name)
{
    return VfsPath{TestImagePath(name), QString()};
}

// A test image as the thumbnail view lists it.
VfsNode NodeOf(const QString& name)
{
    const QFileInfo file(TestImagePath(name));
    VfsNode node;
    node.path = TestImageVfsPath(name);
    node.name = file.fileName();
    node.kind = NodeKind::Image;
    node.size = file.size();
    node.modified = file.lastModified().toUTC();
    return node;
}

// The file system, where reading a file can be made to wait (as on a slow
// disk) until it is let go, and a file taken for one only in the cloud;
// what is read, counted.
class BlockingBackend : public FileSystemBackend {
public:
    VfsData Read(const VfsPath& path, qint64 max_size) override
    {
        {
            QMutexLocker lock(&mutex_);
            ++reads_[path];
            while (path == blocked_) {
                let_go_.wait(&mutex_);
            }
        }
        return FileSystemBackend::Read(path, max_size);
    }
    bool IsOnlyInTheCloud(const VfsPath& path) override
    {
        {
            const QMutexLocker lock(&mutex_);
            if (path == in_the_cloud_) {
                return true;
            }
        }
        return FileSystemBackend::IsOnlyInTheCloud(path);
    }
    void SetOnlyInTheCloud(const VfsPath& path)
    {
        const QMutexLocker lock(&mutex_);
        in_the_cloud_ = path;
    }
    int GetReadCount(const VfsPath& path)
    {
        const QMutexLocker lock(&mutex_);
        return reads_.value(path);
    }

    void Block(const VfsPath& path)
    {
        const QMutexLocker lock(&mutex_);
        blocked_ = path;
    }

    void Unblock()
    {
        const QMutexLocker lock(&mutex_);
        blocked_ = VfsPath();
        let_go_.wakeAll();
    }

private:
    QMutex mutex_;
    QWaitCondition let_go_;
    VfsPath blocked_;
    VfsPath in_the_cloud_;
    QHash<VfsPath, int> reads_;
};

}  // namespace

class TestImageInfoDialog : public QObject {
    Q_OBJECT

private slots:
    void init();
    void cleanup();

    void setImage_jpegWithAProfile_listsWhatItIsLike();
    void size_largerFont_larger();
    void showRows_largerFont_moreSpaceAfterTheNames();
    void themeChanged_namesInTheNewThemesColour();
    void setImage_turnedJpeg_saysHowItIsTurnedAndTheSizeUpright();
    void setImage_sixteenBitPng_saysSixteenBits();
    void setImage_animation_countsItsFrames();
    void setImage_animation_saysHowItPlays();
    void setImage_extensionOfAnotherFormat_saysSo();
    void setImage_corruptFile_saysWhyAsThePreviewDoes();
    void setImage_anotherBeforeTheFirstIsShown_showsTheLastOne();
    void setImage_sameImageListedAgain_isNotLoadedAgain();
    void setImage_fileReplaced_isLoadedAgain();
    void setImage_none_saysTheItemIsNotAnImage();
    void copy_putsTheTextOnTheClipboard();
    void minimized_keepsWhatItShowsAndClosedDropsIt();
    void minimizedWhileLoading_showsTheImageOnceLoaded();
    void setImage_onlyInTheCloudFollowingTheSelection_notRead();
    void setImage_onlyInTheCloudAskedFor_read();

private:
    // Gives the dialog the test image name and waits until it is shown.
    QString Describe(const QString& name);

    BlockingBackend backend_;
    std::unique_ptr<Vfs> vfs_;
    std::unique_ptr<ImageLoader> loader_;
    std::unique_ptr<TaskScheduler> scheduler_;
    std::unique_ptr<ImageInfoDialog> dialog_;
};

void TestImageInfoDialog::size_largerFont_larger()
{
    // R3-U05 (M31.5): a fixed size in pixels, 560 × 440: at 32 points a
    // few lines showed. As many lines of its font as at the usual size.
    const auto restore = qScopeGuard([] { ApplyFontSize(0); });
    ApplyFontSize(8);
    ImageInfoDialog small(*loader_, *scheduler_);
    const QSize small_size = small.size();
    ApplyFontSize(11);
    ImageInfoDialog large(*loader_, *scheduler_);
    QVERIFY2(large.height() > small_size.height(),
             qPrintable(QStringLiteral("%1, %2").arg(small_size.height()).arg(large.height())));
    // Made before the font changed and not shown yet: sized by the font now.
    QCOMPARE(small.size(), large.size());
}

void TestImageInfoDialog::showRows_largerFont_moreSpaceAfterTheNames()
{
    // R3-U05 (M31.5): 3 pixels after the names at any size: at 32 points
    // they touched their values ("File size9.41 KiB").
    const auto restore = qScopeGuard([] { ApplyFontSize(0); });
    const auto space = [this] {
        ImageInfoDialog dialog(*loader_, *scheduler_);
        dialog.SetImage(NodeOf(QStringLiteral("png/rgb.png")));
        const auto* info = dialog.findChild<QTextEdit*>(QStringLiteral("info"));
        const QList<QTextFrame*> frames = info->document()->rootFrame()->childFrames();
        const auto* table = frames.isEmpty() ? nullptr : qobject_cast<QTextTable*>(frames.first());
        return table == nullptr ? -1.0
                                : table->cellAt(0, 0).format().toTableCellFormat().rightPadding();
    };
    ApplyFontSize(8);
    const double small = space();
    ApplyFontSize(32);
    const double large = space();
    QVERIFY2(small > 0 && large > small,
             qPrintable(QStringLiteral("%1, %2").arg(small).arg(large)));
}

void TestImageInfoDialog::themeChanged_namesInTheNewThemesColour()
{
    // AP-04 (M31.5): the names of the facts are in the theme's secondary
    // colour, written into the text when it was made: after a change of
    // theme with the dialog open (or the system's, followed) they kept the
    // other theme's, about 2:1 from light to dark, until another image.
    const auto restore = qScopeGuard([] { ApplyTheme(ThemePreference::Dark); });
    ApplyTheme(ThemePreference::Light);
    const QString light = CurrentTheme().text_secondary.name();
    dialog_->SetImage(NodeOf(QStringLiteral("png/rgb.png")));
    QTRY_VERIFY(!dialog_->GetText().contains(QStringLiteral("Loading…")));
    const auto* info = dialog_->findChild<QTextEdit*>(QStringLiteral("info"));
    QVERIFY(info->toHtml().contains(light, Qt::CaseInsensitive));
    ApplyTheme(ThemePreference::Dark);
    const QString dark = CurrentTheme().text_secondary.name();
    QVERIFY(dark != light);
    QTRY_VERIFY2(info->toHtml().contains(dark, Qt::CaseInsensitive), qPrintable(dark));
}

void TestImageInfoDialog::init()
{
    backend_.SetOnlyInTheCloud(VfsPath());  // none
    vfs_ = std::make_unique<Vfs>(backend_);
    loader_ = std::make_unique<ImageLoader>(*vfs_);
    scheduler_ = std::make_unique<TaskScheduler>(2);
    dialog_ = std::make_unique<ImageInfoDialog>(*loader_, *scheduler_);
}

void TestImageInfoDialog::cleanup()
{
    dialog_.reset();
    scheduler_.reset();  // before what its tasks use
    loader_.reset();
    vfs_.reset();
}

QString TestImageInfoDialog::Describe(const QString& name)
{
    QSignalSpy shown(dialog_.get(), &ImageInfoDialog::ImageShown);
    dialog_->SetImage(NodeOf(name));
    [&shown] {
        QVERIFY(shown.wait());
    }();
    return dialog_->GetText();
}

void TestImageInfoDialog::setImage_jpegWithAProfile_listsWhatItIsLike()
{
    // docs/milestones/M10-progress-diagnostics.md, 圖 2.
    const QString name = QStringLiteral("jpeg/icc-display-p3.jpg");
    const QSize size = QImageReader(TestImagePath(name)).size();
    QSignalSpy shown(dialog_.get(), &ImageInfoDialog::ImageShown);
    dialog_->SetImage(NodeOf(name));
    QVERIFY(dialog_->IsLoading());
    QVERIFY(dialog_->GetText().contains(QStringLiteral("Loading…")));
    QVERIFY(shown.wait());
    QVERIFY(!dialog_->IsLoading());

    const QStringList lines = dialog_->GetText().split(u'\n');
    QCOMPARE(lines.at(0), QStringLiteral("Name: icc-display-p3.jpg"));
    QCOMPARE(lines.at(1), QStringLiteral("Location: ") + NodeOf(name).path.ToDisplayString());
    QVERIFY2(lines.at(2).startsWith(QLatin1String("File size: ")) &&
                 lines.at(2).contains(
                     QStringLiteral("(%1 bytes)").arg(QLocale().toString(NodeOf(name).size))),
             qPrintable(lines.at(2)));
    QVERIFY(lines.at(3).startsWith(QLatin1String("Modified: ")));
    QCOMPARE(lines.mid(4, 3),
             (QStringList{
                 QStringLiteral("Format: JPEG"),
                 QStringLiteral("Size: %1 × %2 pixels").arg(size.width()).arg(size.height()),
                 QStringLiteral("Bit depth: 8 bits per channel"),
             }));
    QVERIFY2(lines.at(7).startsWith(QLatin1String("Colors: Display P3")) &&
                 lines.at(7).endsWith(QLatin1String("(ICC profile), converted to sRGB")),
             qPrintable(lines.at(7)));
    QCOMPARE(lines.at(8), QStringLiteral("Orientation: Normal"));
    QVERIFY2(lines.at(9).startsWith(QLatin1String("Decoder: libjpeg-turbo")),
             qPrintable(lines.at(9)));
    QVERIFY2(lines.at(10).startsWith(QLatin1String("Time: Read ")) &&
                 lines.at(10).contains(QLatin1String(" ms, decode ")),
             qPrintable(lines.at(10)));
    QCOMPARE(lines.size(), 11);
    QCOMPARE(dialog_->windowTitle(), QStringLiteral("Image Information - icc-display-p3.jpg"));
}

void TestImageInfoDialog::setImage_turnedJpeg_saysHowItIsTurnedAndTheSizeUpright()
{
    // Stored lying down (EXIF 6): shown upright, as the pages are.
    const QString name = QStringLiteral("jpeg/orientation-6.jpg");
    const QSize stored = QImageReader(TestImagePath(name)).size();
    const QString text = Describe(name);
    QVERIFY2(text.contains(QStringLiteral("Orientation: Turned 90° clockwise")), qPrintable(text));
    QVERIFY2(
        text.contains(QStringLiteral("Size: %1 × %2 pixels")
                          .arg(qMin(stored.width(), stored.height()))
                          .arg(qMax(stored.width(), stored.height()))) ||
            text.contains(
                QStringLiteral("Size: %1 × %2 pixels").arg(stored.height()).arg(stored.width())),
        qPrintable(text));
}

void TestImageInfoDialog::setImage_sixteenBitPng_saysSixteenBits()
{
    const QString text = Describe(QStringLiteral("png/16bit.png"));
    QVERIFY2(text.contains(QLatin1String("Bit depth: 16 bits per channel")), qPrintable(text));
    QVERIFY2(text.contains(QLatin1String("Colors: Not given: taken as sRGB")), qPrintable(text));
}

void TestImageInfoDialog::setImage_animation_countsItsFrames()
{
    const QString text = Describe(QStringLiteral("qt/animated.gif"));
    QVERIFY2(text.contains(QRegularExpression(QStringLiteral("\\nFrames: [2-9]\\d*\\n"))),
             qPrintable(text));
    const QString still = Describe(QStringLiteral("png/rgb.png"));
    QVERIFY2(!still.contains(QLatin1String("Frames:")), qPrintable(still));
}

void TestImageInfoDialog::setImage_animation_saysHowItPlays()
{
    // docs/milestones/M12-animation.md: after its frames, how many times it
    // plays as the file says, and how long it plays once at 1x: 100 + 100 +
    // 20 + 50 + 1000 ms, the frame of 0 ms shown for 0.1 s.
    const QString text = Describe(QStringLiteral("qt/animation.gif"));
    QVERIFY2(text.contains(QStringLiteral("\nFrames: 5\nPlays: Forever\nLength of one loop: 1.27 "
                                          "seconds (frames of 10 ms or less are shown for "
                                          "0.1 s)\n")),
             qPrintable(text));
    const QString loops = Describe(QStringLiteral("qt/animation-loops.gif"));
    QVERIFY2(loops.contains(
                 QStringLiteral("\nFrames: 2\nPlays: 3 times\nLength of one loop: 0.20 seconds\n")),
             qPrintable(loops));
    const QString once = Describe(QStringLiteral("qt/animation-once.gif"));
    QVERIFY2(once.contains(QStringLiteral("\nPlays: Once\n")), qPrintable(once));
    // AVIF: the track's length (docs/milestones/M24-core-fixes.md), two
    // thirtieths of a second.
    const QString sequence = Describe(QStringLiteral("avif/sequence.avif"));
    QVERIFY2(sequence.contains(QStringLiteral("\nLength of one loop: 0.07 seconds\n")),
             qPrintable(sequence));
    const QString still = Describe(QStringLiteral("png/rgb.png"));
    QVERIFY2(!still.contains(QLatin1String("Plays:")), qPrintable(still));
    QVERIFY2(!still.contains(QLatin1String("Length of one loop:")), qPrintable(still));
}

void TestImageInfoDialog::setImage_extensionOfAnotherFormat_saysSo()
{
    const QString text = Describe(QStringLiteral("other/png-named.jpg"));
    QVERIFY2(text.contains(QLatin1String("Format: PNG (the extension is .jpg)")), qPrintable(text));
    // The loader's warning, in English as in the log.
    QVERIFY2(text.contains(QLatin1String("Warnings:\n  extension .jpg, actually PNG")),
             qPrintable(text));
}

void TestImageInfoDialog::setImage_corruptFile_saysWhyAsThePreviewDoes()
{
    const QString text = Describe(QStringLiteral("broken/jpeg-corrupt.jpg"));
    QVERIFY2(text.contains(QLatin1String("Error: Corrupt file")), qPrintable(text));
    QVERIFY2(text.contains(QLatin1String("Stage: Decoding")), qPrintable(text));
    QVERIFY2(text.contains(QStringLiteral("Format and decoder: JPEG · libjpeg-turbo")),
             qPrintable(text));
    QVERIFY2(text.contains(QLatin1String("Message: ")), qPrintable(text));
    QVERIFY2(!text.contains(QLatin1String("Size: ")), qPrintable(text));
}

void TestImageInfoDialog::setImage_anotherBeforeTheFirstIsShown_showsTheLastOne()
{
    // Pages turned while the window is open: the page now.
    QSignalSpy shown(dialog_.get(), &ImageInfoDialog::ImageShown);
    dialog_->SetImage(NodeOf(QStringLiteral("jpeg/baseline.jpg")));
    dialog_->SetImage(NodeOf(QStringLiteral("png/rgb.png")));
    QVERIFY(shown.wait());
    QVERIFY(scheduler_->WaitForIdle(10000));
    QCoreApplication::processEvents();  // anything still queued
    QCOMPARE(shown.count(), 1);
    QVERIFY(dialog_->GetText().startsWith(QLatin1String("Name: rgb.png\n")));
    QVERIFY(dialog_->GetText().contains(QLatin1String("Format: PNG")));
}

void TestImageInfoDialog::setImage_sameImageListedAgain_isNotLoadedAgain()
{
    // The page opened from the command line gets its size once its folder
    // is listed: the same image, as it is listed now.
    const QString name = QStringLiteral("png/rgb.png");
    VfsNode unlisted = NodeOf(name);
    unlisted.size = 0;
    unlisted.modified = QDateTime();
    QSignalSpy shown(dialog_.get(), &ImageInfoDialog::ImageShown);
    dialog_->SetImage(unlisted);
    QVERIFY(shown.wait());
    QVERIFY(!dialog_->GetText().contains(QLatin1String("File size:")));

    dialog_->SetImage(NodeOf(name));

    QVERIFY(!dialog_->IsLoading());
    QVERIFY(dialog_->GetText().contains(QLatin1String("File size:")));
    QVERIFY(dialog_->GetText().contains(QLatin1String("Format: PNG")));
    QVERIFY(scheduler_->WaitForIdle(10000));
    QCoreApplication::processEvents();
    QCOMPARE(shown.count(), 1);
}

void TestImageInfoDialog::setImage_fileReplaced_isLoadedAgain()
{
    // Refreshed after the file was replaced: the same path, another file.
    QTemporaryDir folder;
    QVERIFY(folder.isValid());
    const QString path = folder.filePath(QStringLiteral("page.png"));
    const auto node_of = [&path] {
        const QFileInfo file(path);
        VfsNode node;
        node.path = VfsPath{path, QString()};
        node.name = file.fileName();
        node.kind = NodeKind::Image;
        node.size = file.size();
        node.modified = file.lastModified().toUTC();
        return node;
    };
    QVERIFY(QFile::copy(TestImagePath(QStringLiteral("png/rgb.png")), path));
    const VfsNode before = node_of();
    QSignalSpy shown(dialog_.get(), &ImageInfoDialog::ImageShown);
    dialog_->SetImage(before);
    QVERIFY(shown.wait());
    QVERIFY(QFile::remove(path));
    QVERIFY(QFile::copy(TestImagePath(QStringLiteral("jpeg/baseline.jpg")), path));
    QVERIFY(node_of().size != before.size);

    dialog_->SetImage(node_of());

    QVERIFY(dialog_->IsLoading());
    QVERIFY(shown.wait());
    QVERIFY2(dialog_->GetText().contains(QLatin1String("Format: JPEG")),
             qPrintable(dialog_->GetText()));
}

void TestImageInfoDialog::setImage_none_saysTheItemIsNotAnImage()
{
    Describe(QStringLiteral("png/rgb.png"));

    dialog_->SetImage(std::nullopt);

    QCOMPARE(dialog_->GetText(), QStringLiteral("The current item is not an image"));
    QCOMPARE(dialog_->windowTitle(), QStringLiteral("Image Information"));
    QVERIFY(!dialog_->IsLoading());
}

void TestImageInfoDialog::copy_putsTheTextOnTheClipboard()
{
    // The offscreen platform's clipboard, not the user's.
    QCOMPARE(QGuiApplication::platformName(), QStringLiteral("offscreen"));
    Describe(QStringLiteral("png/rgb.png"));
    QGuiApplication::clipboard()->clear();

    dialog_->findChild<QPushButton*>(QStringLiteral("copyButton"))->click();

    QCOMPARE(QGuiApplication::clipboard()->text(), dialog_->GetText());
}

void TestImageInfoDialog::minimized_keepsWhatItShowsAndClosedDropsIt()
{
    // Hidden by the system (X11's window manager minimizes it with the main
    // window, M24): what it shows stays, and its copy too. Closed, it is
    // dropped as before.
    dialog_->show();
    QVERIFY(QTest::qWaitForWindowExposed(dialog_.get()));
    const QString text = Describe(QStringLiteral("png/rgb.png"));
    dialog_->setWindowState(Qt::WindowMinimized);
    QTRY_VERIFY(dialog_->isMinimized());
    dialog_->setWindowState(Qt::WindowNoState);
    QTRY_VERIFY(!dialog_->isMinimized());
    QCOMPARE(dialog_->GetText(), text);
    QVERIFY(!dialog_->IsLoading());

    dialog_->close();
    QCOMPARE(dialog_->GetText(), QStringLiteral("The current item is not an image"));
}

void TestImageInfoDialog::minimizedWhileLoading_showsTheImageOnceLoaded()
{
    // Minimized while loading (M24: "Loading…" until another page).
    dialog_->show();
    QVERIFY(QTest::qWaitForWindowExposed(dialog_.get()));
    backend_.Block(NodeOf(QStringLiteral("png/rgb.png")).path);
    auto unblock = qScopeGuard([this] { backend_.Unblock(); });
    QSignalSpy shown(dialog_.get(), &ImageInfoDialog::ImageShown);
    dialog_->SetImage(NodeOf(QStringLiteral("png/rgb.png")));
    dialog_->setWindowState(Qt::WindowMinimized);
    QTRY_VERIFY(dialog_->isMinimized());
    QVERIFY(dialog_->IsLoading());
    unblock.dismiss();
    backend_.Unblock();
    QVERIFY(shown.wait());
    dialog_->setWindowState(Qt::WindowNoState);
    QVERIFY(!dialog_->IsLoading());
    QVERIFY(dialog_->GetText().startsWith(QStringLiteral("Name: rgb.png\n")));
}

void TestImageInfoDialog::setImage_onlyInTheCloudFollowingTheSelection_notRead()
{
    // Following the selection of the thumbnails, as their thumbnails do
    // (M25): a file only in the cloud is not downloaded; what is listed of
    // it, and why the rest is not (docs/milestones/M31-bug-fixes.md).
    const QString name = QStringLiteral("png/rgb.png");
    backend_.SetOnlyInTheCloud(TestImageVfsPath(name));
    const int reads = backend_.GetReadCount(TestImageVfsPath(name));  // by the tests before
    QSignalSpy shown(dialog_.get(), &ImageInfoDialog::ImageShown);
    dialog_->SetImage(NodeOf(name), false);
    QTRY_VERIFY(!dialog_->IsLoading());
    QVERIFY(scheduler_->WaitForIdle(10000));
    QCOMPARE(backend_.GetReadCount(TestImageVfsPath(name)), reads);
    QVERIFY(dialog_->GetText().contains(QLatin1String("File size:")));
    QVERIFY2(dialog_->GetText().contains(QLatin1String("Only in the cloud")),
             qPrintable(dialog_->GetText()));
    // Asked for then (Ctrl+I): read.
    dialog_->SetImage(NodeOf(name), true);
    QVERIFY(shown.wait());
    QVERIFY(dialog_->GetText().contains(QLatin1String("Format: PNG")));
}

void TestImageInfoDialog::setImage_onlyInTheCloudAskedFor_read()
{
    // Asked for (Ctrl+I, the modes of pages): read, as opening it does (M25).
    const QString name = QStringLiteral("png/rgb.png");
    backend_.SetOnlyInTheCloud(TestImageVfsPath(name));
    const int reads = backend_.GetReadCount(TestImageVfsPath(name));  // by the tests before
    QSignalSpy shown(dialog_.get(), &ImageInfoDialog::ImageShown);
    dialog_->SetImage(NodeOf(name), true);
    QVERIFY(shown.wait());
    QVERIFY(backend_.GetReadCount(TestImageVfsPath(name)) > reads);
    QVERIFY(dialog_->GetText().contains(QLatin1String("Format: PNG")));
}

}  // namespace tsuzuku

QTEST_MAIN(tsuzuku::TestImageInfoDialog)
#include "test_ImageInfoDialog.moc"
