#include "diagnostics/EnvironmentInfo.h"

#include <QByteArray>
#include <QImageReader>
#include <QSysInfo>

#include <archive.h>
#include <avif/avif.h>
#include <jconfig.h>
#include <jxl/decode.h>
#include <png.h>
#include <turbojpeg.h>
#include <webp/decode.h>
#include <zip.h>

namespace tsuzuku {

namespace {

// libjpeg-turbo, libjxl and libarchive pack versions as
// major * 1000000 + minor * 1000 + patch.
QString UnpackDecimalVersion(unsigned long version)
{
    return QStringLiteral("%1.%2.%3")
        .arg(version / 1000000)
        .arg(version / 1000 % 1000)
        .arg(version % 1000);
}

// libwebp packs versions as 0xMMmmpp.
QString UnpackHexVersion(int version)
{
    return QStringLiteral("%1.%2.%3")
        .arg(version >> 16)
        .arg((version >> 8) & 0xff)
        .arg(version & 0xff);
}

// libavif and the AV1 codecs it was built with, for example "1.4.2 (dav1d [dec]:1.5.4)".
QString AvifVersion()
{
    char codecs[256] = {};
    avifCodecVersions(codecs);
    const QString version = QString::fromLatin1(avifVersion());
    if (codecs[0] == '\0') {
        return version;
    }
    return QStringLiteral("%1 (%2)").arg(version, QString::fromLatin1(codecs));
}

// libarchive and the compression libraries it was built with. The details string
// looks like "libarchive 3.8.1 zlib/1.3.1 liblzma/5.8.1 ...".
QString LibarchiveVersion()
{
    const QString version =
        UnpackDecimalVersion(static_cast<unsigned long>(archive_version_number()));
    QStringList parts =
        QString::fromLatin1(archive_version_details()).split(QLatin1Char(' '), Qt::SkipEmptyParts);
    if (parts.size() <= 2) {
        return version;
    }
    parts.remove(0, 2);
    return QStringLiteral("%1 (%2)").arg(version, parts.join(QLatin1Char(' ')));
}

bool TurboJpegReady()
{
    tjhandle handle = tj3Init(TJINIT_DECOMPRESS);
    if (handle == nullptr) {
        return false;
    }
    tj3Destroy(handle);
    return true;
}

}  // namespace

EnvironmentInfo EnvironmentInfo::Collect()
{
    EnvironmentInfo info;
    info.app_version = QStringLiteral(TSUZUKU_VERSION);
    info.qt_version = QString::fromLatin1(qVersion());
    info.os = QStringLiteral("%1 (%2, %3)")
                  .arg(QSysInfo::prettyProductName(), QSysInfo::kernelVersion(),
                       QSysInfo::currentCpuArchitecture());

    // Versions reported by the libraries at run time, except libjpeg-turbo:
    // TurboJPEG has no function for it, so this is the version of the headers
    // built against (the DLL comes from the same vcpkg build).
    info.libraries = {
        {QStringLiteral("libjpeg-turbo"), UnpackDecimalVersion(LIBJPEG_TURBO_VERSION_NUMBER)},
        {QStringLiteral("libpng"), QString::fromLatin1(png_get_libpng_ver(nullptr))},
        {QStringLiteral("libwebp"), UnpackHexVersion(WebPGetDecoderVersion())},
        {QStringLiteral("libavif"), AvifVersion()},
        {QStringLiteral("libjxl"), UnpackDecimalVersion(JxlDecoderVersion())},
        {QStringLiteral("libzip"), QString::fromLatin1(zip_libzip_version())},
        {QStringLiteral("libarchive"), LibarchiveVersion()},
    };

    const char* av1_decoder = avifCodecName(AVIF_CODEC_CHOICE_AUTO, AVIF_CODEC_FLAG_CAN_DECODE);
    info.av1_decoder = av1_decoder != nullptr ? QString::fromLatin1(av1_decoder) : QString();
    info.turbojpeg_ready = TurboJpegReady();

    for (const QByteArray& format : QImageReader::supportedImageFormats()) {
        info.qt_image_formats << QString::fromLatin1(format);
    }
    return info;
}

QString EnvironmentInfo::ToText() const
{
    QStringList lines{
        QStringLiteral("Tsuzuku %1").arg(app_version),
        QStringLiteral("Qt %1").arg(qt_version),
        QStringLiteral("OS: %1").arg(os),
    };
    for (const LibraryVersion& library : libraries) {
        lines << QStringLiteral("%1 %2").arg(library.name, library.version);
    }
    lines << QStringLiteral("AV1 decoder: %1")
                 .arg(av1_decoder.isEmpty() ? QStringLiteral("none") : av1_decoder);
    lines << QStringLiteral("TurboJPEG: %1")
                 .arg(turbojpeg_ready ? QStringLiteral("ready")
                                      : QStringLiteral("initialization failed"));
    lines
        << QStringLiteral("Qt image formats: %1").arg(qt_image_formats.join(QStringLiteral(", ")));
    return lines.join(QLatin1Char('\n'));
}

}  // namespace tsuzuku
