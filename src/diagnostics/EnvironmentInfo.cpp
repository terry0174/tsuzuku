#include "diagnostics/EnvironmentInfo.h"

#include <QByteArray>
#include <QGuiApplication>
#include <QImageReader>
#include <QSysInfo>

#include <avif/avif.h>
#include <turbojpeg.h>

#include "archive/FilenameDecoder.h"
#include "diagnostics/LibraryVersions.h"

namespace tsuzuku {

namespace {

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

    info.libraries = {
        {QStringLiteral("libjpeg-turbo"), LibjpegTurboVersion()},
        {QStringLiteral("libpng"), LibpngVersion()},
        {QStringLiteral("libwebp"), LibwebpVersion()},
        {QStringLiteral("libavif"), LibavifVersion()},
        {QStringLiteral("libjxl"), LibjxlVersion()},
        {QStringLiteral("libzip"), LibzipVersion()},
        {QStringLiteral("libarchive"), LibarchiveVersion()},
        {QStringLiteral("stb_image_resize2"), StbImageResizeVersion()},
    };

    const char* av1_decoder = avifCodecName(AVIF_CODEC_CHOICE_AUTO, AVIF_CODEC_FLAG_CAN_DECODE);
    info.av1_decoder = av1_decoder != nullptr ? QString::fromLatin1(av1_decoder) : QString();
    info.turbojpeg_ready = TurboJpegReady();
    info.platform = QGuiApplication::platformName();

    for (const QByteArray& format : QImageReader::supportedImageFormats()) {
        info.qt_image_formats << QString::fromLatin1(format);
    }
    for (const FilenameDecoder::Encoding encoding :
         {FilenameDecoder::Encoding::ShiftJis, FilenameDecoder::Encoding::Big5,
          FilenameDecoder::Encoding::Gbk, FilenameDecoder::Encoding::EucKr}) {
        if (!FilenameDecoder::IsAvailable(encoding)) {
            info.missing_filename_encodings << FilenameDecoder::DisplayNameOf(encoding);
        }
    }
    return info;
}

QString EnvironmentInfo::ToText() const
{
    QStringList lines{
        QStringLiteral("Tsuzuku %1").arg(app_version),
        QStringLiteral("Qt %1").arg(qt_version),
        QStringLiteral("OS: %1").arg(os),
        QStringLiteral("Platform: %1").arg(platform.isEmpty() ? QStringLiteral("none") : platform),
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
    if (!missing_filename_encodings.isEmpty()) {
        lines << QStringLiteral("File name encodings missing: %1")
                     .arg(missing_filename_encodings.join(QStringLiteral(", ")));
    }
    return lines.join(QLatin1Char('\n'));
}

}  // namespace tsuzuku
