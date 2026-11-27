#include "DecodeCheck.h"

#include <QCommandLineParser>
#include <QDir>
#include <QDirIterator>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QImageWriter>
#include <QMap>
#include <QMutex>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSet>
#include <QThread>
#include <QThreadPool>

#include <algorithm>
#include <atomic>
#include <iterator>
#include <memory>
#include <optional>
#include <utility>
#include <vector>

#include "core/PageGeometry.h"
#include "image/AnimationDecoder.h"
#include "image/FormatSniffer.h"
#include "image/ImageLoader.h"
#include "image/Orientation.h"
#include "image/PageLoader.h"
#include "image/Resampler.h"
#include "utils/NaturalSort.h"
#include "vfs/ArchiveBackend.h"
#include "vfs/FileSystemBackend.h"
#include "vfs/Vfs.h"

namespace tsuzuku::decode_check {

namespace {

// The names of the interpolations, as in settings.json (viewer.preview_mode.
// interpolation).
constexpr std::pair<Interpolation, const char*> kInterpolationNames[] = {
    {Interpolation::Auto, "auto"},         {Interpolation::NearestNeighbor, "nearest"},
    {Interpolation::Bilinear, "bilinear"}, {Interpolation::Bicubic, "bicubic"},
    {Interpolation::Lanczos, "lanczos"},
};

QString NameOf(Interpolation interpolation)
{
    for (const auto& [each, name] : kInterpolationNames) {
        if (each == interpolation) {
            return QLatin1String(name);
        }
    }
    return {};
}

constexpr ImageFormat kFormats[] = {
    ImageFormat::Jpeg,   ImageFormat::Png,  ImageFormat::Gif, ImageFormat::WebP, ImageFormat::Avif,
    ImageFormat::JpegXl, ImageFormat::Tiff, ImageFormat::Bmp, ImageFormat::Heif,
};

// What happened to one file, for the table, the CSV report and the summary.
struct Row {
    QString file;  // relative to the input folder, with native separators
    bool decoded = false;
    QString format;  // from the header; empty when unknown
    QSize size;      // upright, the image's own size (also for thumbnails)
    QSize stored_size;
    QSize thumbnail;      // with --thumbnail: the thumbnail's size; invalid otherwise
    QSize page;           // with --page: the size of the page shown; invalid otherwise
    int orientation = 0;  // the EXIF value; 0 when not decoded
    QString colour;       // e.g. "sRGB" or "Display P3 > sRGB"
    int bit_depth = 0;
    int frames = 0;
    QString decoder;
    double read_ms = 0.0;
    double decode_ms = 0.0;
    double scale_ms = 0.0;  // with --thumbnail or --page
    QStringList warnings;
    QString stage;   // "read" or "decode" when not decoded
    QString reason;  // e.g. "corrupt"
    QString message;
    QString output_error;  // when the PNG could not be written
    // With --frames, of an animation: the frames decoded (all, unless one
    // failed: a warning says why), the time all took (decoding, and scaling
    // as the preview mode does with --page), the longest for one, and what
    // they take kept as shown.
    int frames_decoded = 0;
    double frames_ms = 0.0;
    double frame_max_ms = 0.0;
    qint64 frames_bytes = 0;

    // Decoding, and scaling a thumbnail or a page down.
    double TotalMs() const { return decode_ms + scale_ms; }

    QString Result() const
    {
        if (!decoded) {
            return QStringLiteral("ERROR");
        }
        return warnings.isEmpty() ? QStringLiteral("OK") : QStringLiteral("WARNING");
    }

    // The warnings, or why the file failed.
    QString Detail() const
    {
        QStringList parts = warnings;
        if (!decoded) {
            parts << QStringLiteral("%1: %2").arg(stage, message.isEmpty() ? reason : message);
        }
        if (!output_error.isEmpty()) {
            parts << output_error;
        }
        return parts.join(QStringLiteral("; "));
    }
};

QString Size(const QSize& size)
{
    return size.isValid() ? QStringLiteral("%1x%2").arg(size.width()).arg(size.height())
                          : QStringLiteral("-");
}

// What the frames of an animation take, in megabytes with one decimal.
QString FramesMegabytes(const Row& row)
{
    return QString::number(static_cast<double>(row.frames_bytes) / (1 << 20), 'f', 1);
}

QString TableHeader()
{
    return QStringLiteral("%1 %2 %3 %4 %5 %6  %7")
        .arg(QStringLiteral("Result"), -8)
        .arg(QStringLiteral("Format"), -8)
        .arg(QStringLiteral("Size"), -11)
        .arg(QStringLiteral("Orient"), -6)
        .arg(QStringLiteral("Colour"), -20)
        .arg(QStringLiteral("Decode ms"), 9)
        .arg(QStringLiteral("File"));
}

QString TableLine(const Row& row)
{
    QString line =
        QStringLiteral("%1 %2 %3 %4 %5 %6  %7")
            .arg(row.Result(), -8)
            .arg(row.format.isEmpty() ? QStringLiteral("-") : row.format, -8)
            .arg(Size(row.size), -11)
            .arg(row.decoded ? QString::number(row.orientation) : QStringLiteral("-"), -6)
            .arg(row.decoded ? row.colour : QStringLiteral("-"), -20)
            .arg(row.decoded ? QString::number(row.TotalMs(), 'f', 1) : QStringLiteral("-"), 9)
            .arg(row.file);
    const QString detail = row.Detail();
    if (!detail.isEmpty()) {
        line += QStringLiteral("  ") + detail;
    }
    if (row.frames_decoded > 0) {
        line += QStringLiteral("  frames: %1 in %2 ms, %3 ms each on average (at most %4), %5 MB")
                    .arg(row.frames_decoded)
                    .arg(QString::number(row.frames_ms, 'f', 1),
                         QString::number(row.frames_ms / row.frames_decoded, 'f', 1),
                         QString::number(row.frame_max_ms, 'f', 1), FramesMegabytes(row));
    }
    return line;
}

// A CSV field: quoted when it has a comma, a quote or a line break.
QString CsvField(const QString& text)
{
    if (!text.contains(QLatin1Char(',')) && !text.contains(QLatin1Char('"')) &&
        !text.contains(QLatin1Char('\n')) && !text.contains(QLatin1Char('\r'))) {
        return text;
    }
    QString quoted = text;
    quoted.replace(QLatin1Char('"'), QStringLiteral("\"\""));
    return QLatin1Char('"') + quoted + QLatin1Char('"');
}

// UTF-8 with a byte order mark and CRLF line ends, so that Excel reads it.
bool WriteCsv(const QString& path, const std::vector<Row>& rows)
{
    QStringList lines{QStringLiteral(
        "result,format,width,height,stored_width,stored_height,orientation,colour,bit_depth,"
        "frames,decoder,read_ms,decode_ms,file,stage,reason,detail,scale_ms,thumbnail_width,"
        "thumbnail_height,page_width,page_height,frames_decoded,frames_ms,frame_max_ms,"
        "frames_mb")};
    for (const Row& row : rows) {
        const auto number = [&row](int value) {
            return row.decoded ? QString::number(value) : QString();
        };
        const bool thumbnail = row.decoded && row.thumbnail.isValid();
        const bool page = row.decoded && row.page.isValid();
        QStringList fields{row.Result(),
                           row.format,
                           number(row.size.width()),
                           number(row.size.height()),
                           number(row.stored_size.width()),
                           number(row.stored_size.height()),
                           number(row.orientation),
                           row.colour,
                           number(row.bit_depth),
                           number(row.frames),
                           row.decoder,
                           QString::number(row.read_ms, 'f', 1),
                           QString::number(row.decode_ms, 'f', 1),
                           row.file,
                           row.stage,
                           row.reason,
                           row.Detail(),
                           thumbnail || page ? QString::number(row.scale_ms, 'f', 1) : QString(),
                           thumbnail ? QString::number(row.thumbnail.width()) : QString(),
                           thumbnail ? QString::number(row.thumbnail.height()) : QString(),
                           page ? QString::number(row.page.width()) : QString(),
                           page ? QString::number(row.page.height()) : QString()};
        const bool frames = row.frames_decoded > 0;
        fields << (frames ? QString::number(row.frames_decoded) : QString())
               << (frames ? QString::number(row.frames_ms, 'f', 1) : QString())
               << (frames ? QString::number(row.frame_max_ms, 'f', 1) : QString())
               << (frames ? FramesMegabytes(row) : QString());
        for (QString& field : fields) {
            field = CsvField(field);
        }
        lines << fields.join(QLatin1Char(','));
    }
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly)) {
        return false;
    }
    file.write("\xEF\xBB\xBF");
    file.write(lines.join(QStringLiteral("\r\n")).append(QStringLiteral("\r\n")).toUtf8());
    return file.commit();
}

// The path of an image relative to root, with '/': inside an archive, the
// archive's then the path in it, as if the archive were a folder.
QString RelativePath(const QDir& root, const VfsPath& path)
{
    const QString file = root.relativeFilePath(path.host);
    return path.inner.isEmpty() ? file : file + u'/' + path.inner;
}

// Where the PNG of an image goes: the same place under png_folder as the
// image under root, named name.jpg.png, so that an image and a PNG of the
// same name stay apart.
QString PngPath(const QString& png_folder, const QDir& root, const VfsPath& path)
{
    return QDir(png_folder).filePath(RelativePath(root, path) + QStringLiteral(".png"));
}

// The folders of the PNG files, made before decoding starts: QDir::mkpath()
// from several threads at once fails now and then when they need the same
// new folder.
bool MakePngFolders(const QString& png_folder, const QDir& root, const QList<VfsPath>& files,
                    QString* failed)
{
    QSet<QString> folders;
    for (const VfsPath& file : files) {
        folders.insert(QFileInfo(PngPath(png_folder, root, file)).absolutePath());
    }
    for (const QString& folder : folders) {
        if (!QDir().mkpath(folder)) {
            *failed = folder;
            return false;
        }
    }
    return true;
}

// Fills row with why loading failed. A read error says its kind, e.g.
// "read failed (Encrypted: AES-256)": in an archive, the detail alone would
// not tell.
void SetFailure(Row& row, const LoadError& error)
{
    row.format = error.detected_format;
    row.decoder = error.decoder;
    row.stage = LoadError::StageName(error.stage).toLower();
    row.reason = LoadError::ReasonName(error.reason);
    row.message = error.message;
    if (error.read_error) {
        QString why = VfsError::KindName(error.read_error->kind);
        if (!error.read_error->detail.isEmpty()) {
            why += QStringLiteral(": ") + error.read_error->detail;
        }
        row.message = QStringLiteral("%1 (%2)").arg(row.reason, why);
    }
}

// Fills row with what was learned about the image loaded.
void SetLoaded(Row& row, const LoadedImage& loaded)
{
    row.decoded = true;
    row.format = FormatName(loaded.format);
    row.size = OrientedSize(loaded.stored_size, loaded.orientation);
    row.stored_size = loaded.stored_size;
    row.orientation = static_cast<int>(loaded.orientation);
    row.colour = loaded.color_converted ? loaded.color_space + QStringLiteral(" > sRGB")
                                        : loaded.color_space;
    row.bit_depth = loaded.bit_depth;
    row.frames = loaded.frame_count;
    row.decoder = loaded.decoder;
    row.warnings = loaded.warnings;
}

// Loads one file as the preview mode shows it fitted in a window of
// options.page, with its own code (PageLoader): what the page shows, null when
// it failed.
QImage CheckPage(const ImageLoader& loader, const VfsPath& path, const Options& options, Row& row)
{
    LoadedPage page;
    page.path = path;
    LoadError error;
    QElapsedTimer timer;
    timer.start();
    std::optional<QByteArray> data = loader.Read(page.path, &error);
    row.read_ms = static_cast<double>(timer.nsecsElapsed()) / 1e6;
    if (!data) {
        SetFailure(row, error);
        return {};
    }
    PageGeometry geometry;
    geometry.SetDisplayMode(DisplayMode::FitWindow);
    geometry.SetViewport(options.page, 1.0);
    PageLoader::DecodeAndScale(loader, geometry, std::move(*data), page,
                               PageLoader::GetDecoderThreads(), options.interpolation);
    if (!page.image) {
        SetFailure(row, *page.error);
        return {};
    }
    SetLoaded(row, *page.image);
    row.decode_ms = page.decode_ms;
    row.scale_ms = page.scale_ms;
    QImage shown = page.scaled;
    if (shown.isNull()) {
        // At 100%, or enlarged as the page is drawn (nearest neighbour,
        // bilinear): scaled here as it is drawn, for the PNG and the time.
        geometry.SetPage(page.size);
        QElapsedTimer scaling;
        scaling.start();
        shown =
            Resampler::Scale(page.image->image, geometry.GetScaledSize(), options.interpolation);
        if (shown.size() != page.image->image.size()) {
            row.scale_ms = static_cast<double>(scaling.nsecsElapsed()) / 1e6;
        }
    }
    row.page = shown.size();
    return shown;
}

// With --frames, the frames of an animation, as the preview mode plays it
// (AnimationPlayer): decoded one after another, whole; with --page, scaled
// beforehand where the preview mode scales them (shrunk, or enlarged with
// auto, bicubic or Lanczos), else kept as decoded, as it draws them. Each
// saved as PNG with --png, name.gif.001.png and on, after the time is taken.
void CheckFrames(const ImageLoader& loader, const QDir& root, const VfsPath& path,
                 const Options& options, Row& row)
{
    LoadError read_error;
    std::optional<QByteArray> data = loader.Read(path, &read_error);
    if (!data) {
        row.warnings << QStringLiteral("frames: %1").arg(read_error.message);
        return;
    }
    DecodeError error;
    const std::unique_ptr<AnimationDecoder> decoder = AnimationDecoder::Open(
        std::move(*data), loader.GetMaxPixels(), PageLoader::GetDecoderThreads(), &error);
    if (!decoder) {
        row.warnings << QStringLiteral("frames: %1").arg(error.message);
        return;
    }
    QSize target;  // empty: as decoded
    Interpolation interpolation = options.interpolation;
    if (!options.page.isEmpty()) {
        PageGeometry geometry;
        geometry.SetDisplayMode(DisplayMode::FitWindow);
        geometry.SetViewport(options.page, 1.0);
        geometry.SetPage(row.size);
        const double scale = geometry.GetScale();
        if (scale < 1.0 || (scale > 1.0 && Resampler::EnlargesBeforehand(interpolation))) {
            target = geometry.GetScaledSize();
            interpolation = Resampler::Resolve(interpolation, scale < 1.0);
        }
    }
    const int count = decoder->GetFrameCount();
    const int digits = std::max(3, static_cast<int>(QString::number(count).size()));
    for (int i = 0; i < count; ++i) {
        QElapsedTimer timer;
        timer.start();
        std::optional<AnimationFrame> frame = decoder->Next(&error);
        if (!frame) {
            row.warnings << QStringLiteral("frame %1: %2").arg(i + 1).arg(error.message);
            return;
        }
        QImage image = frame->image;
        if (!target.isEmpty()) {
            image = PageLoader::ScaleSafely(image, 0, target, QRect(), interpolation,
                                            PageLoader::GetDecoderThreads());
            if (image.isNull()) {
                row.warnings << QStringLiteral("frame %1: cannot scale it").arg(i + 1);
                return;
            }
        }
        const double ms = static_cast<double>(timer.nsecsElapsed()) / 1e6;
        ++row.frames_decoded;
        row.frames_ms += ms;
        row.frame_max_ms = std::max(row.frame_max_ms, ms);
        row.frames_bytes += image.sizeInBytes();
        if (!options.png_folder.isEmpty()) {
            // Its folder exists: that of the first frame's PNG.
            QString output = PngPath(options.png_folder, root, path);
            output.insert(output.size() - 4,
                          QStringLiteral(".%1").arg(i + 1, digits, 10, QLatin1Char('0')));
            QImageWriter writer(output, "png");
            if (!writer.write(image) && row.output_error.isEmpty()) {
                row.output_error = QStringLiteral("cannot write %1: %2")
                                       .arg(QDir::toNativeSeparators(output), writer.errorString());
            }
        }
    }
}

// Decodes one file, as a thumbnail or a page when asked, and saves what it
// shows as PNG if asked.
Row Check(Vfs& vfs, const ImageLoader& loader, const QDir& root, const VfsPath& path,
          const Options& options)
{
    Row row;
    row.file = QDir::toNativeSeparators(RelativePath(root, path));
    if (path.inner.isEmpty() && KindFromFileName(path.GetName()) == NodeKind::Archive) {
        // An archive that could not be opened (FindImages()): why.
        LoadError error;
        error.path = path;
        error.stage = LoadError::Stage::Read;
        error.reason = LoadError::Reason::ReadFailed;
        error.read_error = vfs.List(path).error;
        if (!error.read_error) {
            error.read_error = VfsError{VfsError::Kind::Other, path, QStringLiteral("not listed")};
        }
        SetFailure(row, error);
        return row;
    }
    QImage image;
    if (!options.page.isEmpty()) {
        image = CheckPage(loader, path, options, row);
    } else {
        LoadOptions load_options;
        if (options.thumbnail > 0) {
            load_options.fit_within = QSize(options.thumbnail, options.thumbnail);
        }
        LoadError error;
        const std::optional<LoadedImage> loaded = loader.Load(path, load_options, &error);
        if (!loaded) {
            SetFailure(row, error);
            return row;
        }
        SetLoaded(row, *loaded);
        if (options.thumbnail > 0) {
            row.thumbnail = loaded->image.size();
            row.scale_ms = loaded->scale_ms;
        }
        row.read_ms = loaded->read_ms;
        row.decode_ms = loaded->decode_ms;
        image = loaded->image;
    }
    if (row.decoded && !options.png_folder.isEmpty()) {
        // Its folder exists: Run() makes the folders first.
        const QString output = PngPath(options.png_folder, root, path);
        QImageWriter writer(output, "png");
        if (!writer.write(image)) {
            row.output_error = QStringLiteral("cannot write %1: %2")
                                   .arg(QDir::toNativeSeparators(output), writer.errorString());
        }
    }
    if (row.decoded && options.frames && row.frames > 1) {
        CheckFrames(loader, root, path, options, row);
    }
    return row;
}

QStringList Summary(const std::vector<Row>& rows, double seconds, int threads, int thumbnail,
                    QSize page, Interpolation interpolation, bool frames)
{
    int ok = 0;
    int warnings = 0;
    int errors = 0;
    QMap<QString, int> formats;
    QMap<QString, int> reasons;
    for (const Row& row : rows) {
        const QString result = row.Result();
        ok += result == QLatin1String("OK") ? 1 : 0;
        warnings += result == QLatin1String("WARNING") ? 1 : 0;
        errors += result == QLatin1String("ERROR") ? 1 : 0;
        ++formats[row.format.isEmpty() ? QStringLiteral("unknown") : row.format];
        if (!row.decoded) {
            ++reasons[row.reason];
        }
    }
    const auto counts = [](const QMap<QString, int>& map) {
        QStringList parts;
        for (auto it = map.cbegin(); it != map.cend(); ++it) {
            parts << QStringLiteral("%1 %2").arg(it.key()).arg(it.value());
        }
        return parts.join(QStringLiteral(", "));
    };
    QStringList lines;
    lines << QStringLiteral("%1 files: %2 OK, %3 warnings, %4 errors.")
                 .arg(rows.size())
                 .arg(ok)
                 .arg(warnings)
                 .arg(errors);
    if (!formats.isEmpty()) {
        lines << QStringLiteral("Formats: %1.").arg(counts(formats));
    }
    if (!reasons.isEmpty()) {
        lines << QStringLiteral("Errors: %1.").arg(counts(reasons));
    }
    std::vector<const Row*> decoded;
    for (const Row& row : rows) {
        if (row.decoded) {
            decoded.push_back(&row);
        }
    }
    std::sort(decoded.begin(), decoded.end(),
              [](const Row* a, const Row* b) { return a->TotalMs() > b->TotalMs(); });
    QStringList slowest;
    for (size_t i = 0; i < std::min<size_t>(decoded.size(), 5); ++i) {
        slowest << QStringLiteral("%1 ms %2")
                       .arg(QString::number(decoded[i]->TotalMs(), 'f', 1), decoded[i]->file);
    }
    if (!slowest.isEmpty()) {
        lines << QStringLiteral("Slowest: %1.").arg(slowest.join(QStringLiteral(", ")));
    }
    if (frames) {
        int animations = 0;
        int frame_count = 0;
        double frames_ms = 0.0;
        for (const Row& row : rows) {
            animations += row.frames_decoded > 0 ? 1 : 0;
            frame_count += row.frames_decoded;
            frames_ms += row.frames_ms;
        }
        lines << (frame_count == 0
                      ? QStringLiteral("Frames: no animations.")
                      : QStringLiteral("Frames: %1 of %2, %3 ms each on average.")
                            .arg(frame_count)
                            .arg(animations == 1 ? QStringLiteral("1 animation")
                                                 : QStringLiteral("%1 animations").arg(animations))
                            .arg(QString::number(frames_ms / frame_count, 'f', 1)));
    }
    QString time = QStringLiteral("Time: %1 s with %2 threads")
                       .arg(QString::number(seconds, 'f', 2))
                       .arg(threads);
    if (thumbnail > 0) {
        time += QStringLiteral(", thumbnails of %1 pixels").arg(thumbnail);
    }
    if (!page.isEmpty()) {
        time += QStringLiteral(", pages of %1x%2 pixels, %3")
                    .arg(page.width())
                    .arg(page.height())
                    .arg(NameOf(interpolation));
    }
    if (frames) {
        time += QStringLiteral(", every frame of the animations");
    }
    lines << time + QLatin1Char('.');
    return lines;
}

}  // namespace

QString Usage()
{
    return QStringLiteral(
        "Usage: tsuzuku-decode-check <folder or file> [options]\n"
        "Decodes every image as Tsuzuku does and lists the results. It only reads.\n"
        "Given an archive (.zip, .cbz), it checks the images in all its folders.\n"
        "\n"
        "Options:\n"
        "  --recursive, -r          Include the subfolders and the archives.\n"
        "  --png <folder>           Save the decoded images (upright, sRGB) as PNG files\n"
        "                           there, in the same folder structure.\n"
        "  --csv <file>             Write the full report as CSV (UTF-8).\n"
        "  --max-megapixels <n>     The pixel limit, in millions of pixels (default 100).\n"
        "  --threads <n>            How many images to decode at once (default: one per\n"
        "                           processor).\n"
        "  --thumbnail <pixels>     Decode thumbnails that fit in a square of this size, as\n"
        "                           the thumbnail view does (JPEG and WebP decode smaller);\n"
        "                           the times include scaling them down.\n"
        "  --page <width>x<height>  Decode and scale each image as the preview mode shows it\n"
        "                           fitted in a window of this size (pixels of the screen);\n"
        "                           the times include scaling it. Not with --thumbnail.\n"
        "  --interpolation <name>   With --page: how the pages are scaled: auto (default),\n"
        "                           nearest, bilinear, bicubic or lanczos.\n"
        "  --frames                 Decode every frame of the animations as the preview mode\n"
        "                           plays them (scaled as it shows them with --page), with\n"
        "                           --png each saved as name.gif.001.png and on. Not with\n"
        "                           --thumbnail.\n"
        "  --help, -h               Show this text.\n");
}

std::optional<Options> ParseArguments(const QStringList& arguments, QString* error)
{
    QCommandLineParser parser;
    const QCommandLineOption recursive({QStringLiteral("recursive"), QStringLiteral("r")}, {});
    const QCommandLineOption png(QStringLiteral("png"), {}, QStringLiteral("folder"));
    const QCommandLineOption csv(QStringLiteral("csv"), {}, QStringLiteral("file"));
    const QCommandLineOption megapixels(QStringLiteral("max-megapixels"), {}, QStringLiteral("n"));
    const QCommandLineOption threads(QStringLiteral("threads"), {}, QStringLiteral("n"));
    const QCommandLineOption thumbnail(QStringLiteral("thumbnail"), {}, QStringLiteral("pixels"));
    const QCommandLineOption page(QStringLiteral("page"), {}, QStringLiteral("size"));
    const QCommandLineOption interpolation(QStringLiteral("interpolation"), {},
                                           QStringLiteral("name"));
    const QCommandLineOption frames(QStringLiteral("frames"), {});
    const QCommandLineOption help({QStringLiteral("help"), QStringLiteral("h")}, {});
    parser.addOptions(
        {recursive, png, csv, megapixels, threads, thumbnail, page, interpolation, frames, help});
    parser.addPositionalArgument(QStringLiteral("path"), {});
    if (!parser.parse(QStringList{QStringLiteral("tsuzuku-decode-check")} + arguments)) {
        *error = parser.errorText();
        return std::nullopt;
    }
    Options options;
    if (parser.isSet(help)) {
        options.help = true;
        return options;
    }
    if (parser.positionalArguments().size() != 1) {
        *error = parser.positionalArguments().isEmpty()
                     ? QStringLiteral("Give a folder or a file to check.")
                     : QStringLiteral("Give only one folder or file.");
        return std::nullopt;
    }
    options.input = parser.positionalArguments().first();
    options.recursive = parser.isSet(recursive);
    options.png_folder = parser.value(png);
    options.csv_file = parser.value(csv);
    if (parser.isSet(megapixels)) {
        bool ok = false;
        options.max_megapixels = parser.value(megapixels).toDouble(&ok);
        // The loader's largest limit, so that the conversion below cannot overflow.
        constexpr double kLargest = static_cast<double>(ImageLoader::kLargestMaxPixels) / 1e6;
        if (!ok || !(options.max_megapixels > 0.0) || !(options.max_megapixels <= kLargest)) {
            *error = QStringLiteral("--max-megapixels needs a number above 0, at most %1.")
                         .arg(kLargest, 0, 'f', 0);
            return std::nullopt;
        }
    }
    if (parser.isSet(threads)) {
        bool ok = false;
        options.threads = parser.value(threads).toInt(&ok);
        if (!ok || options.threads < 1) {
            *error = QStringLiteral("--threads needs a whole number above 0.");
            return std::nullopt;
        }
    }
    if (parser.isSet(thumbnail)) {
        constexpr int kLargestThumbnail = 10000;
        bool ok = false;
        options.thumbnail = parser.value(thumbnail).toInt(&ok);
        if (!ok || options.thumbnail < 1 || options.thumbnail > kLargestThumbnail) {
            *error = QStringLiteral("--thumbnail needs a whole number from 1 to %1.")
                         .arg(kLargestThumbnail);
            return std::nullopt;
        }
    }
    if (parser.isSet(page)) {
        if (parser.isSet(thumbnail)) {
            *error = QStringLiteral("Give --thumbnail or --page, not both.");
            return std::nullopt;
        }
        constexpr int kLargestSide = 20000;
        static const QRegularExpression kSize(QStringLiteral("^([0-9]{1,5})x([0-9]{1,5})$"));
        const QRegularExpressionMatch match = kSize.match(parser.value(page));
        const int width = match.hasMatch() ? match.captured(1).toInt() : 0;
        const int height = match.hasMatch() ? match.captured(2).toInt() : 0;
        if (width < 1 || height < 1 || width > kLargestSide || height > kLargestSide) {
            *error =
                QStringLiteral("--page needs a size such as 1920x1080, each side from 1 to %1.")
                    .arg(kLargestSide);
            return std::nullopt;
        }
        options.page = QSize(width, height);
    }
    if (parser.isSet(interpolation)) {
        if (!parser.isSet(page)) {
            *error = QStringLiteral("--interpolation goes with --page.");
            return std::nullopt;
        }
        const QString name = parser.value(interpolation);
        const auto it =
            std::find_if(std::begin(kInterpolationNames), std::end(kInterpolationNames),
                         [&name](const auto& each) { return name == QLatin1String(each.second); });
        if (it == std::end(kInterpolationNames)) {
            *error = QStringLiteral(
                "--interpolation needs auto, nearest, bilinear, bicubic or lanczos.");
            return std::nullopt;
        }
        options.interpolation = it->first;
    }
    if (parser.isSet(frames)) {
        if (parser.isSet(thumbnail)) {
            *error = QStringLiteral(
                "Give --frames without --thumbnail: thumbnails show the first "
                "frame.");
            return std::nullopt;
        }
        options.frames = true;
    }
    return options;
}

bool IsImageExtension(QStringView extension)
{
    return std::any_of(std::begin(kFormats), std::end(kFormats), [extension](ImageFormat format) {
        return MatchesExtension(format, extension);
    });
}

namespace {

// Adds the images in folder, an archive or a folder in one, and in all its
// folders. An archive that cannot be listed is added itself, for its line.
void AddArchiveImages(Vfs& vfs, const VfsPath& folder, QList<VfsPath>* images)
{
    const VfsListing listing = vfs.List(folder);
    if (listing.error) {
        if (folder.inner.isEmpty()) {
            images->append(folder);
        }
        return;
    }
    for (const VfsNode& node : listing.nodes) {
        if (node.kind == NodeKind::Image) {
            images->append(node.path);
        } else if (node.kind == NodeKind::Folder) {
            AddArchiveImages(vfs, node.path, images);
        }
    }
}

QList<VfsPath> FindImagesWith(const Options& options, Vfs& vfs)
{
    const QFileInfo input(options.input);
    const bool archive_input =
        input.isFile() && KindFromFileName(input.fileName()) == NodeKind::Archive;
    if (input.isFile() && !archive_input) {
        return {VfsPath{input.absoluteFilePath(), QString()}};
    }
    QList<VfsPath> images;
    QDir root;
    if (archive_input) {
        root = input.absoluteDir();
        AddArchiveImages(vfs, VfsPath{input.absoluteFilePath(), QString()}, &images);
    } else if (input.isDir()) {
        root = QDir(input.absoluteFilePath());
        QDirIterator it(
            root.path(), QDir::Files,
            options.recursive ? QDirIterator::Subdirectories : QDirIterator::NoIteratorFlags);
        while (it.hasNext()) {
            const QFileInfo file = it.nextFileInfo();
            if (IsImageExtension(file.suffix())) {
                images << VfsPath{file.absoluteFilePath(), QString()};
            } else if (options.recursive &&
                       KindFromFileName(file.fileName()) == NodeKind::Archive) {
                AddArchiveImages(vfs, VfsPath{file.absoluteFilePath(), QString()}, &images);
            }
        }
    }
    const NaturalCollator collator;
    std::sort(images.begin(), images.end(), [&collator, &root](const VfsPath& a, const VfsPath& b) {
        return collator.Compare(RelativePath(root, a), RelativePath(root, b)) < 0;
    });
    return images;
}

}  // namespace

QList<VfsPath> FindImages(const Options& options)
{
    FileSystemBackend file_system;
    ArchiveBackend archives;
    Vfs vfs(file_system, archives);
    return FindImagesWith(options, vfs);
}

int Run(const Options& options, const std::function<void(const QString&)>& write_line)
{
    const QFileInfo input(options.input);
    if (!input.exists()) {
        write_line(QStringLiteral("Not found: %1").arg(QDir::toNativeSeparators(options.input)));
        return 2;
    }
    QElapsedTimer timer;
    timer.start();
    // One Vfs for finding the images and reading them: the archives stay
    // open between the two.
    FileSystemBackend backend;
    ArchiveBackend archives;
    Vfs vfs(backend, archives);
    const QList<VfsPath> files = FindImagesWith(options, vfs);
    const QDir root = input.isDir() ? QDir(input.absoluteFilePath()) : input.absoluteDir();
    QString failed;
    if (!options.png_folder.isEmpty() &&
        !MakePngFolders(options.png_folder, root, files, &failed)) {
        write_line(QStringLiteral("Cannot create %1").arg(QDir::toNativeSeparators(failed)));
        return 2;
    }

    ImageLoader loader(vfs);
    loader.SetMaxPixels(static_cast<qint64>(options.max_megapixels * 1e6));

    // Each file is decoded in the pool; its line is written as soon as the
    // lines before it are, so the table keeps the order of the files.
    write_line(TableHeader());
    std::vector<std::optional<Row>> done(static_cast<size_t>(files.size()));
    std::vector<Row> rows;
    QMutex mutex;
    QThreadPool pool;
    const int threads = options.threads > 0 ? options.threads : QThread::idealThreadCount();
    pool.setMaxThreadCount(threads);
    // The archives one at a time, each the one being read, as the program
    // reads them (docs/milestones/M18.5-memory.md, 工作項目 4): it keeps its
    // decompressors, so that a solid one is read on in order, not
    // decompressed from its start again for each file.
    QString reading;
    for (qsizetype i = 0; i < files.size(); ++i) {
        if (!files[i].inner.isEmpty() && files[i].host != reading) {
            pool.waitForDone();  // the archive before, read through
            reading = files[i].host;
            archives.SetReading(reading);
        }
        pool.start([&, i] {
            Row row = Check(vfs, loader, root, files[i], options);
            const QMutexLocker lock(&mutex);
            done[static_cast<size_t>(i)] = std::move(row);
            while (rows.size() < done.size() && done[rows.size()]) {
                rows.push_back(std::move(*done[rows.size()]));
                write_line(TableLine(rows.back()));
            }
        });
    }
    pool.waitForDone();

    write_line(QString());
    for (const QString& line :
         Summary(rows, static_cast<double>(timer.elapsed()) / 1000.0, threads, options.thumbnail,
                 options.page, options.interpolation, options.frames)) {
        write_line(line);
    }
    int exit_code =
        std::any_of(rows.begin(), rows.end(), [](const Row& row) { return !row.decoded; }) ? 1 : 0;
    if (std::any_of(rows.begin(), rows.end(),
                    [](const Row& row) { return !row.output_error.isEmpty(); })) {
        exit_code = 2;
    }
    if (!options.csv_file.isEmpty() && !WriteCsv(options.csv_file, rows)) {
        write_line(
            QStringLiteral("Cannot write %1").arg(QDir::toNativeSeparators(options.csv_file)));
        exit_code = 2;
    }
    return exit_code;
}

}  // namespace tsuzuku::decode_check
