#pragma once

#include <QList>
#include <QString>
#include <QStringList>

namespace tsuzuku {

// Name and version of a linked library.
struct LibraryVersion {
    QString name;
    QString version;
};

// Versions of Qt and the linked libraries, and what the runtime supports.
// Written to the log at startup and shown in the About dialog, so that a bug
// report tells exactly which builds were used.
struct EnvironmentInfo {
    QString app_version;
    QString qt_version;  // Qt at run time
    QString os;          // for example "Windows 10 Version 22H2 (10.0.19045, x86_64)"
    QString platform;    // Qt's platform plugin: "windows", on Linux "xcb" or "wayland" (M19)
    QList<LibraryVersion> libraries;
    QString av1_decoder;           // AV1 decoder libavif uses; empty when there is none
    bool turbojpeg_ready = false;  // a TurboJPEG decompressor can be created
    QStringList qt_image_formats;  // formats QImageReader reads (GIF, BMP, TIFF go through Qt)
    // The encodings of names in archives that cannot be decoded here, by
    // their names for the user (FilenameDecoder::IsAvailable(), M24); none
    // usually.
    QStringList missing_filename_encodings;

    // Collects the information. Call after the Qt application object exists,
    // so that Qt can find its image format plugins.
    static EnvironmentInfo Collect();

    // Plain-text report, one item per line, in English (for the log).
    QString ToText() const;
};

}  // namespace tsuzuku
