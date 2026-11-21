#pragma once

#include <QList>
#include <QSize>
#include <QString>
#include <QStringList>

#include <functional>
#include <optional>

#include "core/Interpolation.h"
#include "vfs/VfsPath.h"

namespace tsuzuku::decode_check {

// The decode check tool (docs/milestones/M4-image-decoding.md, 解碼檢查工具):
// decodes every image of a folder with ImageLoader, as the program will, and
// lists what happened. It only reads.

struct Options {
    QString input;  // a folder, or one file
    bool recursive = false;
    QString png_folder;  // where to save the decoded images as PNG; empty for none
    QString csv_file;    // where to write the full report; empty for none
    double max_megapixels = 100.0;
    int threads = 0;    // 0: one per processor
    int thumbnail = 0;  // decode thumbnails that fit in a square of this many pixels; 0: full size
    // Decode and scale as the preview mode shows a page fitted in a window of
    // this size (docs/milestones/M8-cache-and-timing.md); empty: full size.
    QSize page;
    // With page: how the pages are scaled (docs/milestones/
    // M11-interpolation.md), auto as the program's setting unless given.
    Interpolation interpolation = Interpolation::Auto;
    // Decode every frame of the animations as the preview mode plays them
    // (docs/milestones/M12-animation.md), scaled as it shows them with page;
    // with png_folder, each saved as PNG. Not with thumbnail.
    bool frames = false;
    bool help = false;
};

// The usage text, for --help and wrong arguments.
QString Usage();

// The options from the arguments, without the program name; nothing, with the
// reason in error, when they are wrong.
std::optional<Options> ParseArguments(const QStringList& arguments, QString* error);

// Whether a file name extension (without the dot, any case) is one of an image
// format the program knows, e.g. "jpg" or "heic".
bool IsImageExtension(QStringView extension);

// The images to check: options.input itself, or the files with image
// extensions in it (and in its subfolders with options.recursive), in natural
// order of their paths. The images in an archive are checked too, in all its
// folders (docs/milestones/M9-zip-cbz.md, 工作項目 11): when options.input is
// one, and with options.recursive in the folders. An archive that cannot be
// opened is in the list itself: its line says why.
QList<VfsPath> FindImages(const Options& options);

// Checks the images. Writes a table with one line per file, in the order of
// FindImages() as soon as each is known, then a summary: write_line is called
// from one thread at a time. Returns the exit code: 0 when every image
// decoded, 1 when some failed, 2 when the input or an output cannot be used.
int Run(const Options& options, const std::function<void(const QString&)>& write_line);

}  // namespace tsuzuku::decode_check
