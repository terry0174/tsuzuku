#pragma once

#include <QByteArrayView>
#include <QImage>
#include <QSize>
#include <QString>
#include <QStringList>

#include <atomic>
#include <exception>
#include <functional>
#include <optional>
#include <utility>

#include "diagnostics/LoadError.h"
#include "image/FormatSniffer.h"
#include "image/Orientation.h"
#include "vfs/VfsPath.h"

namespace tsuzuku {

class Vfs;

// An image ready to show, upright and in sRGB, with what was learned on the way
// (docs/milestones/M4-image-decoding.md, 解碼流程).
struct LoadedImage {
    QImage image;                                   // Format_RGB32 or Format_ARGB32_Premultiplied
    ImageFormat format = ImageFormat::Unknown;      // from the header
    QString decoder;                                // e.g. "libjpeg-turbo 3.2.1"
    QSize stored_size;                              // as in the file, before the orientation
    Orientation orientation = Orientation::Normal;  // the file's orientation, now applied
    int bit_depth = 8;                              // of each channel in the file
    int frame_count = 1;  // more than 1 for animations: image is the first frame
    // Of an animation, as the file says: how many times it plays (0 for
    // forever) and how long each frame is shown (DecodedImage).
    int plays = 0;
    QList<int> delays_ms;
    int loop_ms = 0;  // when the frames' times are not listed (DecodedImage)
    // An animation's file as read for its page (PageLoader, ReadingLoader),
    // to play it without reading it again: from an archive, that would
    // decompress it again (docs/milestones/M17-rar-7z.md, M12-R5). Empty
    // otherwise.
    QByteArray file;
    QString color_space;           // the colours of the file, e.g. "sRGB" or "Display P3"
    bool color_converted = false;  // converted from color_space to sRGB
    // Where color_space comes from: an ICC profile in the file; what the
    // format declares (AVIF's CICP codes, the profile Qt read from a TIFF);
    // the decoder, which gave sRGB itself (libjxl); or nothing, taken as sRGB.
    enum class ColorSource { None, IccProfile, Declared, Decoder };
    ColorSource color_source = ColorSource::None;
    QStringList warnings;  // e.g. a truncated file, or an extension of another format
    // What the decoder produced, upright: smaller than the image when JPEG
    // and WebP decode a thumbnail smaller.
    QSize decoded_size;
    double read_ms = 0.0;    // reading the file (Load() only)
    double decode_ms = 0.0;  // identifying, decoding, converting the colours, turning upright
    double scale_ms = 0.0;   // scaling a thumbnail down to its box; 0 when it fitted already
};

// What the start of an image file tells, to lay out pages before they are
// loaded (docs/milestones/M13-double-page.md, 讀取頁面的尺寸).
struct ImageHeader {
    QSize size;             // as shown: turned upright by the orientation
    bool animated = false;  // more than one frame; only when asked for
};

// How to load an image.
struct LoadOptions {
    // For a thumbnail: the box, in pixels and upright, that the image is
    // scaled down to fit in (FitWithin), with Qt's smooth scaling; never
    // enlarged. JPEG and WebP decode smaller to begin with. Unset: the full
    // size.
    std::optional<QSize> fit_within;
    // For a page of the preview: the box, in pixels and upright, that it is
    // shown fitted in (docs/milestones/M8-cache-and-timing.md, 縮小解碼).
    // Shown less than half as large as the image, JPEG and WebP decode smaller,
    // never below the size it is shown at; the image is not scaled further,
    // its loader scales it to the size shown. Not with fit_within.
    std::optional<QSize> shown_within;
    // With shown_within: a page wider than high (upright) is shown turned a
    // quarter (auto-rotate; docs/milestones/M27-display-and-switching.md,
    // 設計重點 3), fitted, as it is upright, in shown_within transposed.
    bool wide_turned = false;
    // The threads the decoder may use (DecodeOptions::threads).
    int threads = 1;
};

// Turns image files into images to show (docs/project_plan.md, 圖片載入器):
// reads the file, identifies the format from its header, checks the pixel
// limit, decodes, converts the colours to sRGB and turns the image upright.
// Loading keeps no state between calls, so several threads can load at once
// (M5 runs it in background tasks). Failures and warnings are logged
// (tsuzuku.image).
class ImageLoader {
public:
    static constexpr qint64 kDefaultMaxPixels = 100'000'000;  // performance.max_image_megapixels
    static constexpr qint64 kLargestMaxPixels = 100'000'000'000;  // larger limits are lowered
    static constexpr qint64 kMaxFileSize = qint64(1) << 30;       // 1 GB: larger files are not read
    static constexpr qint64 kHeaderReadSize = 64 * 1024;          // ReadHeader() reads this first

    // vfs must outlive the loader.
    explicit ImageLoader(Vfs& vfs);

    // Images with more pixels than this (1 to kLargestMaxPixels) are refused
    // before they are decoded. Qt's allocation limit (GIF, BMP, TIFF) is raised
    // to fit; it is global to the program and never lowered here, so that a
    // loader does not take away what another one needs. Set it before loading
    // starts.
    void SetMaxPixels(qint64 max_pixels);
    qint64 GetMaxPixels() const { return max_pixels_; }

    // Loads the image at path: Read(), then Decode(). Nothing on failure,
    // with error filled.
    std::optional<LoadedImage> Load(const VfsPath& path, LoadError* error) const;
    std::optional<LoadedImage> Load(const VfsPath& path, const LoadOptions& options,
                                    LoadError* error) const;

    // Reads the file at path (at most kMaxFileSize bytes), for callers that
    // read and decode on different threads. Nothing on failure, with error
    // filled (the read stage) and logged.
    std::optional<QByteArray> Read(const VfsPath& path, LoadError* error) const;

    // Loads the content of a file already read. path names it in errors and
    // the log, and its extension is checked against the format. Memory
    // running out, once more after the relief (SetOutOfMemoryRelief()).
    std::optional<LoadedImage> Decode(const VfsPath& path, QByteArrayView data,
                                      LoadError* error) const;
    std::optional<LoadedImage> Decode(const VfsPath& path, QByteArrayView data,
                                      const LoadOptions& options, LoadError* error) const;

    // What decoding data with options (Decode()) takes in memory at the most,
    // in bytes, for the decoding memory budget (docs/milestones/
    // M18.5-memory.md, 解碼的記憶體預算): from the header, what the decoder
    // allocates (ImageDecoder::DecodeMemory()); a copy of the decoded image
    // while its colours are converted or it is turned upright, of a
    // thumbnail only the small image it is scaled to first; and the file
    // itself, which the decoding task holds. The file's size alone when it
    // will not be decoded (not an image, over the pixel limit): it fails
    // before allocating.
    qint64 EstimateMemory(QByteArrayView data, const LoadOptions& options) const;

    // Called on the decoding thread when memory ran out decoding
    // (LoadError::Reason::OutOfMemory), before decoding once more: the
    // caches let go, and it returns once they did (MemoryWatch::Relief();
    // docs/milestones/M19-linux-cross-platform.md, 系統記憶體不足時). Set it
    // before loading starts.
    void SetOutOfMemoryRelief(std::function<void()> relieve) { relieve_ = std::move(relieve); }

    // What the header of the image at path tells, from its first read_size
    // bytes; from the whole file when they do not tell it (a large profile
    // before a JPEG's frame header, AVIF's boxes after its image data; with
    // animated_too, a GIF whose second frame is beyond them). A WebP or JPEG
    // XL file read in part is an animation by its header's flag, even of
    // one frame. The pixel limit does not apply. Nothing on failure, with
    // error filled; logged as debug messages only, as the page is loaded
    // when shown and fails then.
    std::optional<ImageHeader> ReadHeader(const VfsPath& path, bool animated_too, LoadError* error,
                                          qint64 read_size = kHeaderReadSize) const;

    // Whether reading path would download a file only in the cloud first
    // (Vfs::IsOnlyInTheCloud()): what reads in the background leaves such a
    // file alone (docs/milestones/M25-fixes-and-release.md). Asks for
    // attributes only. Call it from a background thread.
    bool IsOnlyInTheCloud(const VfsPath& path) const;

    // A failure that loading did not report itself: an exception thrown in a
    // background task, for example when memory runs out while reading a large
    // file. exception: null when it was not a std::exception. Logged like the
    // failures loading reports.
    static LoadError Unexpected(const VfsPath& path, LoadError::Stage stage,
                                const std::exception* exception);
    // A failure to read path, in the read stage, by what the reader told:
    // too large, memory running out (an archive's decompressor, M18.5), or
    // otherwise a read failure. Covers too (ThumbnailService), for a folder
    // or an archive that cannot be listed.
    static LoadError ReadFailure(const VfsPath& path, const VfsError& read_error);

private:
    // Decode(), once.
    std::optional<LoadedImage> DecodeOnce(const VfsPath& path, QByteArrayView data,
                                          const LoadOptions& options, LoadError* error) const;

    Vfs& vfs_;
    std::atomic<qint64> max_pixels_{kDefaultMaxPixels};
    std::function<void()> relieve_;
};

}  // namespace tsuzuku
