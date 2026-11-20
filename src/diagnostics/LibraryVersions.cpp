#include "diagnostics/LibraryVersions.h"

#include <QStringList>

#include <archive.h>
#include <avif/avif.h>
#include <jconfig.h>
#include <jxl/decode.h>
#include <png.h>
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

}  // namespace

QString LibjpegTurboVersion()
{
    return UnpackDecimalVersion(LIBJPEG_TURBO_VERSION_NUMBER);
}

QString LibpngVersion()
{
    return QString::fromLatin1(png_get_libpng_ver(nullptr));
}

QString LibwebpVersion()
{
    return UnpackHexVersion(WebPGetDecoderVersion());
}

QString LibavifVersion()
{
    char codecs[256] = {};
    avifCodecVersions(codecs);
    const QString version = QString::fromLatin1(avifVersion());
    if (codecs[0] == '\0') {
        return version;
    }
    return QStringLiteral("%1 (%2)").arg(version, QString::fromLatin1(codecs));
}

QString LibjxlVersion()
{
    return UnpackDecimalVersion(JxlDecoderVersion());
}

QString LibzipVersion()
{
    return QString::fromLatin1(zip_libzip_version());
}

QString LibarchiveVersion()
{
    // The details string looks like "libarchive 3.8.1 zlib/1.3.1 liblzma/5.8.1 ...".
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

QString StbImageResizeVersion()
{
    // Read from the header's first line when the project is configured
    // (third_party/stb_image_resize2/CMakeLists.txt).
    return QStringLiteral(TSUZUKU_STB_IMAGE_RESIZE_VERSION);
}

}  // namespace tsuzuku
