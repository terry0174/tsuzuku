#include <QDir>
#include <QFile>
#include <QImage>
#include <QRegularExpression>
#include <QTemporaryDir>
#include <QTest>

#include <algorithm>

#include "../archive/ZipWriter.h"
#include "../image/ImageCompare.h"
#include "../image/TestImages.h"
#include "DecodeCheck.h"

namespace tsuzuku::decode_check {

namespace {

struct Output {
    int exit_code = -1;
    QStringList lines;
};

Output RunTool(const Options& options)
{
    Output output;
    output.exit_code = Run(options, [&output](const QString& line) { output.lines << line; });
    return output;
}

Options TestImagesOptions()
{
    Options options;
    options.input = TestImagesDir();
    options.recursive = true;
    options.threads = 4;
    return options;
}

// The images in tests/images: those of the manifest, and the reference images
// (which decode without warnings).
QList<TestImage> AllTestImages()
{
    QList<TestImage> images = LoadTestImages();
    const QStringList references =
        QDir(TestImagePath(QStringLiteral("reference"))).entryList({QStringLiteral("*.png")});
    for (const QString& name : references) {
        images << TestImage{QStringLiteral("reference/") + name, {}, {}, {}, {}};
    }
    return images;
}

// The table line of a file (the file column, then two spaces or the end).
QString LineOf(const Output& output, const QString& file)
{
    const QString name = QDir::toNativeSeparators(file);
    for (const QString& line : output.lines) {
        const qsizetype at = line.indexOf(QStringLiteral("  ") + name);
        if (at >= 0 && (line.size() == at + 2 + name.size() ||
                        line.mid(at + 2 + name.size(), 2) == QLatin1String("  "))) {
            return line;
        }
    }
    return {};
}

// Writes a file; false when it cannot be.
bool WriteFile(const QString& path, const QByteArray& content)
{
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(content) == content.size();
}

// The start of a solid RAR 4 archive: the signature, and the main header with
// the solid flag (0x0008). libarchive cannot read them, so they are not
// supported (docs/milestones/M17-rar-7z.md, 待確認問題 8).
QByteArray SolidRar4()
{
    return QByteArray("Rar!\x1A\x07\x00", 7) + QByteArray::fromHex("00007308000d00000000000000");
}

QByteArray ReadTestImage(const QString& file)
{
    QFile image(TestImagePath(file));
    return image.open(QIODevice::ReadOnly) ? image.readAll() : QByteArray();
}

}  // namespace

class TestDecodeCheck : public QObject {
    Q_OBJECT

private slots:
    void parseArguments_everyOption_isRead();
    void parseArguments_noPath_isAnError();
    void parseArguments_badNumber_isAnError();
    void parseArguments_unknownOption_isAnError();
    void findImages_testImages_skipsOtherFiles();
    void findImages_withoutRecursive_staysInTheFolder();
    void run_testImages_reportEachAsTheManifestExpects();
    void run_testImages_summaryCountsTheResults();
    void run_severalThreads_keepTheOrderOfTheFiles();
    void run_pngOption_savesUprightImages();
    void run_csvOption_writesEveryFileInUtf8();
    void run_nonAsciiName_isShownAsIs();
    void run_maxMegapixels_refusesLargerImages();
    void run_missingInput_exitsWithTwo();
    void parseArguments_thumbnail_isRead();
    void parseArguments_badThumbnailSize_isAnError();
    void run_thumbnailOption_decodesThumbnails();
    void parseArguments_page_isRead();
    void parseArguments_badPageSize_isAnError();
    void parseArguments_pageAndThumbnail_isAnError();
    void run_pageOption_decodesAndScalesAsThePreviewDoes();
    void parseArguments_interpolation_isRead();
    void parseArguments_interpolationWithoutPageOrUnknown_isAnError();
    void run_pageEnlarged_isScaledWithTheInterpolation();
    void findImages_archive_listsTheImagesInAllItsFolders();
    void findImages_archiveInFolder_onlyWithRecursive();
    void run_archive_reportsEachImageInIt();
    void run_archivesThatCannotBeOpened_sayWhy();
    void parseArguments_frames_isRead();
    void parseArguments_framesAndThumbnail_isAnError();
    void run_framesOption_decodesEveryFrameOfTheAnimations();
    void run_framesWithPage_scalesThemAsThePreviewDoes();
};

void TestDecodeCheck::parseArguments_everyOption_isRead()
{
    QString error;
    const std::optional<Options> options =
        ParseArguments({QStringLiteral("D:/漫畫"), QStringLiteral("--recursive"),
                        QStringLiteral("--png"), QStringLiteral("out"), QStringLiteral("--csv"),
                        QStringLiteral("report.csv"), QStringLiteral("--max-megapixels"),
                        QStringLiteral("1"), QStringLiteral("--threads"), QStringLiteral("2")},
                       &error);
    QVERIFY2(options.has_value(), qPrintable(error));
    QCOMPARE(options->input, QStringLiteral("D:/漫畫"));
    QVERIFY(options->recursive);
    QCOMPARE(options->png_folder, QStringLiteral("out"));
    QCOMPARE(options->csv_file, QStringLiteral("report.csv"));
    QCOMPARE(options->max_megapixels, 1.0);
    QCOMPARE(options->threads, 2);
    QVERIFY(!options->help);
}

void TestDecodeCheck::parseArguments_noPath_isAnError()
{
    QString error;
    QVERIFY(!ParseArguments({QStringLiteral("--recursive")}, &error));
    QVERIFY(!error.isEmpty());
}

void TestDecodeCheck::parseArguments_badNumber_isAnError()
{
    QString error;
    for (const char* value : {"-5", "0", "1e13", "inf", "nan", "many"}) {
        error.clear();
        QVERIFY2(!ParseArguments({QStringLiteral("a"), QStringLiteral("--max-megapixels"),
                                  QLatin1String(value)},
                                 &error),
                 value);
        QVERIFY2(error.contains(QLatin1String("--max-megapixels")), qPrintable(error));
    }
    QVERIFY(!ParseArguments({QStringLiteral("a"), QStringLiteral("--threads"), QStringLiteral("x")},
                            &error));
    QVERIFY(error.contains(QLatin1String("--threads")));
}

void TestDecodeCheck::parseArguments_unknownOption_isAnError()
{
    QString error;
    QVERIFY(!ParseArguments({QStringLiteral("a"), QStringLiteral("--colour")}, &error));
    QVERIFY(!error.isEmpty());
}

void TestDecodeCheck::findImages_testImages_skipsOtherFiles()
{
    const QList<VfsPath> files = FindImages(TestImagesOptions());
    QCOMPARE(files.size(), AllTestImages().size());  // not README.md, manifest.json
    for (const VfsPath& file : files) {
        QVERIFY2(QFileInfo(file.host).isAbsolute() && file.inner.isEmpty(), qPrintable(file.host));
    }
}

void TestDecodeCheck::findImages_withoutRecursive_staysInTheFolder()
{
    Options options = TestImagesOptions();
    options.input = TestImagePath(QStringLiteral("qt"));
    options.recursive = false;
    QCOMPARE(FindImages(options).size(), LoadTestImages(QStringLiteral("qt/")).size());
    options.input = TestImagesDir();
    QVERIFY(FindImages(options).isEmpty());  // only folders, README.md and manifest.json
}

void TestDecodeCheck::run_testImages_reportEachAsTheManifestExpects()
{
    const Output output = RunTool(TestImagesOptions());
    QCOMPARE(output.exit_code, 1);  // some test images are broken on purpose
    for (const TestImage& test : AllTestImages()) {
        const QString line = LineOf(output, test.file);
        QVERIFY2(!line.isEmpty(), qPrintable(test.file));
        const QString expected = !test.error.isEmpty()     ? QStringLiteral("ERROR")
                                 : !test.warning.isEmpty() ? QStringLiteral("WARNING")
                                                           : QStringLiteral("OK");
        QVERIFY2(line.startsWith(expected + QLatin1Char(' ')), qPrintable(line));
        if (!test.warning.isEmpty()) {
            QVERIFY2(line.contains(test.warning, Qt::CaseInsensitive), qPrintable(line));
        }
    }
    QVERIFY(LineOf(output, QStringLiteral("other/heic-header.heic"))
                .contains(QLatin1String("decode: HEIC is not supported in this version")));
}

void TestDecodeCheck::run_testImages_summaryCountsTheResults()
{
    int ok = 0;
    int warnings = 0;
    int errors = 0;
    const QList<TestImage> tests = AllTestImages();
    for (const TestImage& test : tests) {
        ok += test.error.isEmpty() && test.warning.isEmpty() ? 1 : 0;
        warnings += test.error.isEmpty() && !test.warning.isEmpty() ? 1 : 0;
        errors += test.error.isEmpty() ? 0 : 1;
    }
    const Output output = RunTool(TestImagesOptions());
    const QString summary = QStringLiteral("%1 files: %2 OK, %3 warnings, %4 errors.")
                                .arg(tests.size())
                                .arg(ok)
                                .arg(warnings)
                                .arg(errors);
    QVERIFY2(output.lines.contains(summary), qPrintable(output.lines.join(u'\n')));
    const QString all = output.lines.join(u'\n');
    QVERIFY(all.contains(QLatin1String("Formats: AVIF ")));
    QVERIFY(all.contains(QLatin1String("Errors: corrupt ")));
    QVERIFY(all.contains(QLatin1String("Slowest: ")));
    QVERIFY(all.contains(QLatin1String("Time: ")));
}

void TestDecodeCheck::run_severalThreads_keepTheOrderOfTheFiles()
{
    Options options = TestImagesOptions();
    options.threads = 8;
    const Output output = RunTool(options);
    const QList<VfsPath> files = FindImages(options);
    QCOMPARE(output.lines.first().left(6), QStringLiteral("Result"));
    for (qsizetype i = 0; i < files.size(); ++i) {
        const QString name =
            QDir::toNativeSeparators(QDir(TestImagesDir()).relativeFilePath(files[i].host));
        QVERIFY2(output.lines[i + 1].contains(QStringLiteral("  ") + name), qPrintable(name));
    }
}

void TestDecodeCheck::run_pngOption_savesUprightImages()
{
    QTemporaryDir out;
    QVERIFY(out.isValid());
    // A folder that does not exist yet, two levels deep: the first images,
    // decoded at once, all need it and a subfolder created.
    const QDir png_folder(out.filePath(QStringLiteral("decoded/png")));
    Options options = TestImagesOptions();
    options.png_folder = png_folder.path();
    options.threads = 16;
    const Output output = RunTool(options);
    QVERIFY2(output.exit_code == 1, qPrintable(output.lines.join(u'\n')));  // 2: a PNG not written

    // Every image decoded has its PNG.
    int decoded = 0;
    for (const TestImage& test : AllTestImages()) {
        if (test.error.isEmpty()) {
            ++decoded;
            const QString png = png_folder.filePath(test.file + QStringLiteral(".png"));
            QVERIFY2(QFile::exists(png), qPrintable(png));
        }
    }
    QVERIFY(decoded > 60);

    const QImage turned(png_folder.filePath(QStringLiteral("jpeg/orientation-6.jpg.png")));
    QVERIFY(QuadrantsMatch(turned, LoadReference(QStringLiteral("reference/pattern-rgb.png")), 12));
    const QImage p3(png_folder.filePath(QStringLiteral("png/icc-display-p3.png.png")));
    QVERIFY(QuadrantsMatch(p3, LoadReference(QStringLiteral("reference/pattern-rgb.png")), 2));
    QVERIFY(!QFile::exists(png_folder.filePath(QStringLiteral("broken/jpeg-corrupt.jpg.png"))));
}

void TestDecodeCheck::run_csvOption_writesEveryFileInUtf8()
{
    QTemporaryDir out;
    QVERIFY(out.isValid());
    Options options = TestImagesOptions();
    options.csv_file = out.filePath(QStringLiteral("report.csv"));
    RunTool(options);

    QFile file(options.csv_file);
    QVERIFY(file.open(QIODevice::ReadOnly));
    const QByteArray bytes = file.readAll();
    QVERIFY(bytes.startsWith("\xEF\xBB\xBF"));
    const QStringList lines =
        QString::fromUtf8(bytes.mid(3)).split(QStringLiteral("\r\n"), Qt::SkipEmptyParts);
    QCOMPARE(lines.size(), AllTestImages().size() + 1);
    QVERIFY(lines.first().startsWith(QLatin1String("result,format,width,height,")));
    const QString row = *std::find_if(lines.begin(), lines.end(), [](const QString& line) {
        return line.contains(QDir::toNativeSeparators(QStringLiteral("jpeg/orientation-6.jpg")));
    });
    QVERIFY2(row.startsWith(QLatin1String("OK,JPEG,64,48,48,64,6,sRGB,8,1,libjpeg-turbo ")),
             qPrintable(row));
}

void TestDecodeCheck::run_nonAsciiName_isShownAsIs()
{
    QTemporaryDir folder;
    QVERIFY(folder.isValid());
    const QString name = QStringLiteral("第１話 ページ.png");
    QVERIFY(QFile::copy(TestImagePath(QStringLiteral("png/rgb.png")), folder.filePath(name)));
    Options options;
    options.input = folder.path();
    const Output output = RunTool(options);
    QCOMPARE(output.exit_code, 0);
    QVERIFY2(LineOf(output, name).startsWith(QLatin1String("OK ")),
             qPrintable(output.lines.join(u'\n')));
}

void TestDecodeCheck::run_maxMegapixels_refusesLargerImages()
{
    Options options;
    options.input = TestImagePath(QStringLiteral("png/rgb.png"));  // one file: 64 x 48
    options.max_megapixels = 0.003;                                // 3000 pixels
    const Output output = RunTool(options);
    QCOMPARE(output.exit_code, 1);
    const QString line = LineOf(output, QStringLiteral("rgb.png"));
    QVERIFY2(line.startsWith(QLatin1String("ERROR ")), qPrintable(line));
    QVERIFY2(line.contains(QLatin1String("more than the limit")), qPrintable(line));
}

void TestDecodeCheck::run_missingInput_exitsWithTwo()
{
    Options options;
    options.input = TestImagePath(QStringLiteral("no such folder"));
    const Output output = RunTool(options);
    QCOMPARE(output.exit_code, 2);
    QVERIFY(output.lines.first().startsWith(QLatin1String("Not found: ")));
}

void TestDecodeCheck::parseArguments_thumbnail_isRead()
{
    QString error;
    const std::optional<Options> options = ParseArguments(
        {QStringLiteral("D:/漫畫"), QStringLiteral("--thumbnail"), QStringLiteral("200")}, &error);
    QVERIFY2(options.has_value(), qPrintable(error));
    QCOMPARE(options->thumbnail, 200);
    const std::optional<Options> plain = ParseArguments({QStringLiteral("D:/漫畫")}, &error);
    QVERIFY(plain.has_value());
    QCOMPARE(plain->thumbnail, 0);  // full size
}

void TestDecodeCheck::parseArguments_badThumbnailSize_isAnError()
{
    QString error;
    for (const char* value : {"0", "-1", "10001", "2.5", "big"}) {
        error.clear();
        QVERIFY2(
            !ParseArguments(
                {QStringLiteral("a"), QStringLiteral("--thumbnail"), QLatin1String(value)}, &error),
            value);
        QVERIFY2(error.contains(QLatin1String("--thumbnail")), qPrintable(error));
    }
}

void TestDecodeCheck::run_thumbnailOption_decodesThumbnails()
{
    // As the thumbnail view does: the size column keeps the image's size, the
    // PNG files are the thumbnails, and the summary says so.
    QTemporaryDir out;
    QVERIFY(out.isValid());
    Options options = TestImagesOptions();
    options.thumbnail = 32;
    options.png_folder = out.filePath(QStringLiteral("thumbnails"));
    options.csv_file = out.filePath(QStringLiteral("report.csv"));
    const Output output = RunTool(options);
    QCOMPARE(output.exit_code, 1);  // the broken files

    const QString line = LineOf(output, QStringLiteral("jpeg/orientation-6.jpg"));
    QVERIFY2(line.startsWith(QLatin1String("OK ")), qPrintable(line));
    QVERIFY2(line.contains(QLatin1String(" 64x48 ")), qPrintable(line));
    const QImage thumbnail(
        QDir(options.png_folder).filePath(QStringLiteral("jpeg/orientation-6.jpg.png")));
    QCOMPARE(thumbnail.size(), QSize(32, 24));
    QVERIFY(QuadrantsMatch(thumbnail,
                           LoadReference(QStringLiteral("reference/pattern-rgb.png"))
                               .scaled(32, 24, Qt::IgnoreAspectRatio, Qt::SmoothTransformation),
                           12));
    QVERIFY2(std::any_of(output.lines.begin(), output.lines.end(),
                         [](const QString& text) {
                             return text.contains(QLatin1String("thumbnails of 32 pixels"));
                         }),
             qPrintable(output.lines.join(u'\n')));

    QFile file(options.csv_file);
    QVERIFY(file.open(QIODevice::ReadOnly));
    const QStringList lines =
        QString::fromUtf8(file.readAll().mid(3)).split(QStringLiteral("\r\n"));
    // The page's columns (M8) after the thumbnail's, then the frames' (M12).
    QVERIFY2(lines.first().endsWith(
                 QLatin1String(",scale_ms,thumbnail_width,thumbnail_height,page_width,page_height,"
                               "frames_decoded,frames_ms,frame_max_ms,frames_mb")),
             qPrintable(lines.first()));
    const QString row = *std::find_if(lines.begin(), lines.end(), [](const QString& text) {
        return text.contains(QDir::toNativeSeparators(QStringLiteral("jpeg/orientation-6.jpg")));
    });
    QVERIFY2(row.endsWith(QLatin1String(",32,24,,,,,,")), qPrintable(row));
}

void TestDecodeCheck::parseArguments_page_isRead()
{
    // docs/milestones/M8-cache-and-timing.md, 效能量測與最佳化.
    QString error;
    const std::optional<Options> options = ParseArguments(
        {QStringLiteral("D:/漫畫"), QStringLiteral("--page"), QStringLiteral("1920x1080")}, &error);
    QVERIFY2(options.has_value(), qPrintable(error));
    QCOMPARE(options->page, QSize(1920, 1080));
    const std::optional<Options> plain = ParseArguments({QStringLiteral("D:/漫畫")}, &error);
    QVERIFY(plain.has_value());
    QVERIFY(plain->page.isEmpty());  // not as pages
}

void TestDecodeCheck::parseArguments_badPageSize_isAnError()
{
    QString error;
    for (const char* value :
         {"1920", "0x1080", "1920x0", "-1x10", "1920x1080x2", "1920*1080", "20001x10", "wide"}) {
        error.clear();
        QVERIFY2(!ParseArguments(
                     {QStringLiteral("a"), QStringLiteral("--page"), QLatin1String(value)}, &error),
                 value);
        QVERIFY2(error.contains(QLatin1String("--page")), qPrintable(error));
    }
}

void TestDecodeCheck::parseArguments_pageAndThumbnail_isAnError()
{
    QString error;
    QVERIFY(
        !ParseArguments({QStringLiteral("a"), QStringLiteral("--page"), QStringLiteral("1920x1080"),
                         QStringLiteral("--thumbnail"), QStringLiteral("200")},
                        &error));
    QVERIFY2(
        error.contains(QLatin1String("--page")) && error.contains(QLatin1String("--thumbnail")),
        qPrintable(error));
}

void TestDecodeCheck::run_pageOption_decodesAndScalesAsThePreviewDoes()
{
    // Fitted in the page as the preview mode fits it in the window: the
    // 64 x 48 images are scaled down to 32 x 24 in a 40 x 24 page; the PNG
    // files are what the page shows, and the summary says so.
    QTemporaryDir out;
    QVERIFY(out.isValid());
    Options options = TestImagesOptions();
    options.page = QSize(40, 24);
    options.png_folder = out.filePath(QStringLiteral("pages"));
    options.csv_file = out.filePath(QStringLiteral("report.csv"));
    const Output output = RunTool(options);
    QCOMPARE(output.exit_code, 1);  // the broken files

    const QString line = LineOf(output, QStringLiteral("jpeg/orientation-6.jpg"));
    QVERIFY2(line.startsWith(QLatin1String("OK ")), qPrintable(line));
    QVERIFY2(line.contains(QLatin1String(" 64x48 ")), qPrintable(line));
    const QImage page(
        QDir(options.png_folder).filePath(QStringLiteral("jpeg/orientation-6.jpg.png")));
    QCOMPARE(page.size(), QSize(32, 24));
    QVERIFY(QuadrantsMatch(page,
                           LoadReference(QStringLiteral("reference/pattern-rgb.png"))
                               .scaled(32, 24, Qt::IgnoreAspectRatio, Qt::SmoothTransformation),
                           12));
    QVERIFY2(std::any_of(output.lines.begin(), output.lines.end(),
                         [](const QString& text) {
                             return text.contains(QLatin1String("pages of 40x24 pixels"));
                         }),
             qPrintable(output.lines.join(u'\n')));

    QFile file(options.csv_file);
    QVERIFY(file.open(QIODevice::ReadOnly));
    const QStringList lines =
        QString::fromUtf8(file.readAll().mid(3)).split(QStringLiteral("\r\n"));
    QVERIFY2(lines.first().endsWith(
                 QLatin1String(",scale_ms,thumbnail_width,thumbnail_height,page_width,page_height,"
                               "frames_decoded,frames_ms,frame_max_ms,frames_mb")),
             qPrintable(lines.first()));
    const QString row = *std::find_if(lines.begin(), lines.end(), [](const QString& text) {
        return text.contains(QDir::toNativeSeparators(QStringLiteral("jpeg/orientation-6.jpg")));
    });
    QVERIFY2(row.endsWith(QLatin1String(",,,32,24,,,,")), qPrintable(row));
    // The time scaling took is there (a tenth of a millisecond at most here).
    const QStringList fields = row.split(QLatin1Char(','));
    bool number = false;
    fields.value(fields.size() - 9).toDouble(&number);
    QVERIFY2(number, qPrintable(row));
}

void TestDecodeCheck::parseArguments_frames_isRead()
{
    QString error;
    const std::optional<Options> options =
        ParseArguments({QStringLiteral("D:/動畫"), QStringLiteral("--frames"),
                        QStringLiteral("--page"), QStringLiteral("1920x1080")},
                       &error);
    QVERIFY2(options.has_value(), qPrintable(error));
    QVERIFY(options->frames);
    QCOMPARE(options->page, QSize(1920, 1080));
    QVERIFY(!ParseArguments({QStringLiteral("D:/動畫")}, &error)->frames);
}

void TestDecodeCheck::parseArguments_framesAndThumbnail_isAnError()
{
    // Thumbnails show the first frame.
    QString error;
    QVERIFY(!ParseArguments({QStringLiteral("a"), QStringLiteral("--frames"),
                             QStringLiteral("--thumbnail"), QStringLiteral("200")},
                            &error));
    QVERIFY2(
        error.contains(QLatin1String("--frames")) && error.contains(QLatin1String("--thumbnail")),
        qPrintable(error));
}

void TestDecodeCheck::run_framesOption_decodesEveryFrameOfTheAnimations()
{
    // docs/milestones/M12-animation.md, 解碼檢查工具: every frame decoded as
    // the preview mode plays it, how long that took and what the frames take,
    // each saved as PNG; nothing more for a still image.
    QTemporaryDir folder;
    QTemporaryDir out;
    QVERIFY(folder.isValid() && out.isValid());
    QVERIFY(WriteFile(folder.filePath(QStringLiteral("animation.gif")),
                      ReadTestImage(QStringLiteral("qt/animation.gif"))));
    QVERIFY(WriteFile(folder.filePath(QStringLiteral("still.png")),
                      ReadTestImage(QStringLiteral("png/rgb.png"))));
    Options options;
    options.input = folder.path();
    options.frames = true;
    options.png_folder = out.filePath(QStringLiteral("png"));
    options.csv_file = out.filePath(QStringLiteral("report.csv"));
    const Output output = RunTool(options);
    QCOMPARE(output.exit_code, 0);

    const QString line = LineOf(output, QStringLiteral("animation.gif"));
    QVERIFY2(line.startsWith(QLatin1String("OK ")), qPrintable(line));
    QVERIFY2(line.contains(QRegularExpression(QStringLiteral(
                 "  frames: 5 in [0-9.]+ ms, [0-9.]+ ms each on average \\(at most [0-9.]+\\), "
                 "0\\.1 MB$"))),
             qPrintable(line));
    QVERIFY2(!LineOf(output, QStringLiteral("still.png")).contains(QLatin1String("frames:")),
             qPrintable(LineOf(output, QStringLiteral("still.png"))));
    QVERIFY2(output.lines.indexOf(QRegularExpression(
                 QStringLiteral("^Frames: 5 of 1 animation, [0-9.]+ ms each on average\\.$"))) >= 0,
             qPrintable(output.lines.join(u'\n')));

    // The frames, as the decoders give them.
    const QDir png(options.png_folder);
    for (int i = 1; i <= 5; ++i) {
        const QImage frame(
            png.filePath(QStringLiteral("animation.gif.%1.png").arg(i, 3, 10, QLatin1Char('0'))));
        const QImage reference =
            LoadReference(QStringLiteral("reference/qt-animation-%1.png").arg(i));
        QCOMPARE(frame.convertToFormat(QImage::Format_ARGB32_Premultiplied),
                 reference.convertToFormat(QImage::Format_ARGB32_Premultiplied));
    }
    QVERIFY(!QFile::exists(png.filePath(QStringLiteral("animation.gif.006.png"))));
    QVERIFY(QFile::exists(png.filePath(QStringLiteral("still.png.png"))));
    QVERIFY(!QFile::exists(png.filePath(QStringLiteral("still.png.001.png"))));

    QFile file(options.csv_file);
    QVERIFY(file.open(QIODevice::ReadOnly));
    const QStringList lines =
        QString::fromUtf8(file.readAll().mid(3)).split(QStringLiteral("\r\n"), Qt::SkipEmptyParts);
    QCOMPARE(lines.size(), 3);
    const QStringList animation = lines.at(1).split(QLatin1Char(','));
    QCOMPARE(animation.value(animation.size() - 4), QStringLiteral("5"));
    QCOMPARE(animation.last(), QStringLiteral("0.1"));
    QVERIFY2(lines.at(2).endsWith(QLatin1String(",,,,")), qPrintable(lines.at(2)));
}

void TestDecodeCheck::run_framesWithPage_scalesThemAsThePreviewDoes()
{
    // Shrunk to the page as the preview mode prepares them.
    QTemporaryDir folder;
    QTemporaryDir out;
    QVERIFY(folder.isValid() && out.isValid());
    QVERIFY(WriteFile(folder.filePath(QStringLiteral("animation.webp")),
                      ReadTestImage(QStringLiteral("webp/animation.webp"))));
    Options options;
    options.input = folder.path();
    options.frames = true;
    options.page = QSize(32, 24);
    options.png_folder = out.filePath(QStringLiteral("png"));
    const Output output = RunTool(options);
    QCOMPARE(output.exit_code, 0);
    for (int i = 1; i <= 5; ++i) {
        const QImage frame(
            QDir(options.png_folder)
                .filePath(QStringLiteral("animation.webp.%1.png").arg(i, 3, 10, QLatin1Char('0'))));
        QCOMPARE(frame.size(), QSize(32, 24));
    }
    QVERIFY2(
        LineOf(output, QStringLiteral("animation.webp")).contains(QLatin1String("frames: 5 in ")),
        qPrintable(LineOf(output, QStringLiteral("animation.webp"))));
}

void TestDecodeCheck::findImages_archive_listsTheImagesInAllItsFolders()
{
    // An archive given is looked into, all its folders; what is not an image
    // is skipped (docs/milestones/M9-zip-cbz.md, 工作項目 11).
    QTemporaryDir folder;
    QVERIFY(folder.isValid());
    const QString zip = folder.filePath(QStringLiteral("第1巻.zip"));
    QVERIFY(WriteFile(zip, test::WriteZip({
                               test::ZipEntry{.name = "b/1.png", .data = "x"},
                               test::ZipEntry{.name = "10.png", .data = "x"},
                               test::ZipEntry{.name = "a/"},
                               test::ZipEntry{.name = "a/1.jpg", .data = "x"},
                               test::ZipEntry{.name = "2.png", .data = "x"},
                               test::ZipEntry{.name = "readme.txt", .data = "x"},
                               test::ZipEntry{.name = "inner.zip", .data = "x"},
                           })));
    Options options;
    options.input = zip;
    QStringList inner;
    for (const VfsPath& file : FindImages(options)) {
        QCOMPARE(file.host, zip);
        inner << file.inner;
    }
    QCOMPARE(inner, (QStringList{QStringLiteral("2.png"), QStringLiteral("10.png"),
                                 QStringLiteral("a/1.jpg"), QStringLiteral("b/1.png")}));
}

void TestDecodeCheck::findImages_archiveInFolder_onlyWithRecursive()
{
    QTemporaryDir folder;
    QVERIFY(folder.isValid());
    QVERIFY(QFile::copy(TestImagePath(QStringLiteral("png/rgb.png")),
                        folder.filePath(QStringLiteral("cover.png"))));
    const QString cbz = folder.filePath(QStringLiteral("book.cbz"));
    QVERIFY(WriteFile(cbz, test::WriteZip({test::ZipEntry{.name = "001.png", .data = "x"}})));
    Options options;
    options.input = folder.path();
    QCOMPARE(FindImages(options).size(), 1);  // cover.png
    options.recursive = true;
    const QList<VfsPath> files = FindImages(options);
    QCOMPARE(files.size(), 2);
    QCOMPARE(files[0].host, cbz);
    QCOMPARE(files[0].inner, QStringLiteral("001.png"));
    QCOMPARE(files[1].host, folder.filePath(QStringLiteral("cover.png")));
}

void TestDecodeCheck::run_archive_reportsEachImageInIt()
{
    QTemporaryDir folder;
    QVERIFY(folder.isValid());
    const QByteArray png = ReadTestImage(QStringLiteral("png/rgb.png"));
    QVERIFY(!png.isEmpty());
    const QString zip = folder.filePath(QStringLiteral("book.zip"));
    QVERIFY(WriteFile(zip, test::WriteZip({
                               test::ZipEntry{.name = QStringLiteral("第1話/001.png").toUtf8(),
                                              .data = png,
                                              .method = 8,
                                              .utf8 = true},
                               test::ZipEntry{.name = "002.png", .data = "not an image"},
                               test::ZipEntry{.name = "003.png", .data = png, .encrypted = true},
                           })));
    Options options;
    options.input = zip;
    options.png_folder = folder.filePath(QStringLiteral("png"));
    const Output output = RunTool(options);
    const QString all = output.lines.join(u'\n');
    QVERIFY2(output.exit_code == 1, qPrintable(all));
    // Named as if the archive were a folder.
    QVERIFY2(
        LineOf(output, QStringLiteral("book.zip/第1話/001.png")).startsWith(QLatin1String("OK ")),
        qPrintable(all));
    QVERIFY2(LineOf(output, QStringLiteral("book.zip/002.png")).startsWith(QLatin1String("ERROR ")),
             qPrintable(all));
    QVERIFY2(LineOf(output, QStringLiteral("book.zip/003.png"))
                 .contains(QLatin1String("read: read failed (Encrypted: ZIP (ZipCrypto))")),
             qPrintable(all));
    QVERIFY2(all.contains(QLatin1String("3 files: 1 OK, 0 warnings, 2 errors.")), qPrintable(all));
    QVERIFY(QFile::exists(folder.filePath(QStringLiteral("png/book.zip/第1話/001.png.png"))));
}

void TestDecodeCheck::run_archivesThatCannotBeOpened_sayWhy()
{
    // Each has its line, with the reason: a damaged archive, and one this
    // version cannot read.
    QTemporaryDir folder;
    QVERIFY(folder.isValid());
    QVERIFY(WriteFile(folder.filePath(QStringLiteral("broken.cbz")), "not an archive"));
    QVERIFY(WriteFile(folder.filePath(QStringLiteral("book.rar")), SolidRar4()));
    Options options;
    options.input = folder.path();
    options.recursive = true;
    const Output output = RunTool(options);
    const QString all = output.lines.join(u'\n');
    QVERIFY2(output.exit_code == 1, qPrintable(all));
    QVERIFY2(LineOf(output, QStringLiteral("broken.cbz"))
                 .contains(QLatin1String("read: read failed (Corrupt archive")),
             qPrintable(all));
    QVERIFY2(LineOf(output, QStringLiteral("book.rar"))
                 .contains(QLatin1String("read: read failed (Not supported: RAR 4 solid)")),
             qPrintable(all));
    QVERIFY2(all.contains(QLatin1String("2 files: 0 OK, 0 warnings, 2 errors.")), qPrintable(all));
}

void TestDecodeCheck::parseArguments_interpolation_isRead()
{
    // docs/milestones/M11-interpolation.md: named as in settings.json, auto
    // unless given.
    QString error;
    const auto plain = ParseArguments(
        {QStringLiteral("a"), QStringLiteral("--page"), QStringLiteral("1920x1080")}, &error);
    QVERIFY2(plain, qPrintable(error));
    QCOMPARE(plain->interpolation, Interpolation::Auto);
    for (const auto& [name, interpolation] : {std::pair{"auto", Interpolation::Auto},
                                              std::pair{"nearest", Interpolation::NearestNeighbor},
                                              std::pair{"bilinear", Interpolation::Bilinear},
                                              std::pair{"bicubic", Interpolation::Bicubic},
                                              std::pair{"lanczos", Interpolation::Lanczos}}) {
        const auto options = ParseArguments(
            {QStringLiteral("a"), QStringLiteral("--page"), QStringLiteral("1920x1080"),
             QStringLiteral("--interpolation"), QLatin1String(name)},
            &error);
        QVERIFY2(options, qPrintable(error));
        QCOMPARE(options->interpolation, interpolation);
    }
}

void TestDecodeCheck::parseArguments_interpolationWithoutPageOrUnknown_isAnError()
{
    QString error;
    QVERIFY(!ParseArguments(
        {QStringLiteral("a"), QStringLiteral("--interpolation"), QStringLiteral("lanczos")},
        &error));
    QVERIFY2(error.contains(QLatin1String("--page")), qPrintable(error));
    QVERIFY(
        !ParseArguments({QStringLiteral("a"), QStringLiteral("--page"), QStringLiteral("1920x1080"),
                         QStringLiteral("--interpolation"), QStringLiteral("cubic")},
                        &error));
    QVERIFY2(error.contains(QLatin1String("lanczos")), qPrintable(error));
}

void TestDecodeCheck::run_pageEnlarged_isScaledWithTheInterpolation()
{
    // Enlarged twice in a 128 x 96 page: by nearest neighbour as blocks of
    // 2 x 2 pixels, as the program draws it; by Lanczos beforehand. The
    // summary says with what.
    QTemporaryDir out;
    QVERIFY(out.isValid());
    Options options = TestImagesOptions();
    options.input = TestImagePath(QStringLiteral("reference"));
    options.page = QSize(128, 96);
    const auto page_of = [&out](const QString& folder) {
        return QImage(QDir(out.filePath(folder)).filePath(QStringLiteral("pattern-rgb.png.png")))
            .convertToFormat(QImage::Format_RGB32);
    };

    options.interpolation = Interpolation::NearestNeighbor;
    options.png_folder = out.filePath(QStringLiteral("nearest"));
    const Output nearest_output = RunTool(options);
    QCOMPARE(nearest_output.exit_code, 0);
    const QImage nearest = page_of(QStringLiteral("nearest"));
    QCOMPARE(nearest.size(), QSize(128, 96));
    for (int y = 0; y < nearest.height(); y += 2) {
        for (int x = 0; x < nearest.width(); x += 2) {
            QCOMPARE(nearest.pixel(x + 1, y + 1), nearest.pixel(x, y));
        }
    }
    QVERIFY2(nearest_output.lines.last().contains(QLatin1String("pages of 128x96 pixels, nearest")),
             qPrintable(nearest_output.lines.last()));

    options.interpolation = Interpolation::Lanczos;
    options.png_folder = out.filePath(QStringLiteral("lanczos"));
    const Output lanczos_output = RunTool(options);
    QCOMPARE(lanczos_output.exit_code, 0);
    const QImage lanczos = page_of(QStringLiteral("lanczos"));
    QCOMPARE(lanczos.size(), QSize(128, 96));
    QVERIFY(lanczos != nearest);
    QVERIFY2(lanczos_output.lines.last().contains(QLatin1String("pages of 128x96 pixels, lanczos")),
             qPrintable(lanczos_output.lines.last()));
}

}  // namespace tsuzuku::decode_check

QTEST_GUILESS_MAIN(tsuzuku::decode_check::TestDecodeCheck)
#include "test_DecodeCheck.moc"
